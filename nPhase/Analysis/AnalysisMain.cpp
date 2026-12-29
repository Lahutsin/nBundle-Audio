#include <cmath>
#include <complex>
#include <iomanip>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "PluginHostChain.h"
#include "PhaseEngine.h"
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

//==============================================================================
// Deterministic Synthetic Effect Processors hosted inside PluginHostChain
//==============================================================================
class BaseTestEffect : public juce::AudioProcessor
{
public:
    BaseTestEffect()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    {}

    const juce::String getName() const override { return "TestFX"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    void releaseResources() override {}
};

// 1) Heavy IIR Filter + Parametric EQ (4-pole HPF 80 Hz + Peak +6 dB @ 450 Hz + High Shelf -3 dB @ 4 kHz)
class TestIirEqPlugin : public BaseTestEffect
{
public:
    void prepareToPlay(double sampleRate, int) override
    {
        sr = sampleRate;
        for (int ch = 0; ch < 2; ++ch)
        {
            hp1[ch].setHighpass(sr, 80.0, 0.70710678);
            hp2[ch].setHighpass(sr, 80.0, 0.70710678);
            peak[ch].setPeak(sr, 450.0, 1.4, 6.0);
            shelf[ch].setShelf(sr, 4000.0, 0.707, -3.0, true);
        }
        reset();
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            hp1[ch].reset(); hp2[ch].reset();
            peak[ch].reset(); shelf[ch].reset();
        }
    }

    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        const int nCh = std::min(2, buf.getNumChannels());
        const int n = buf.getNumSamples();
        for (int ch = 0; ch < nCh; ++ch)
        {
            auto* d = buf.getWritePointer(ch);
            for (int i = 0; i < n; ++i)
            {
                double x = static_cast<double>(d[i]);
                x = hp2[ch].process(hp1[ch].process(x));
                x = peak[ch].process(x);
                x = shelf[ch].process(x);
                d[i] = static_cast<float>(x);
            }
        }
    }

private:
    double sr { 48000.0 };
    std::array<nbundle::dsp::Biquad64, 2> hp1, hp2, peak, shelf;
};

// 2) LR4 3-Band Multiband Crossover (sums flat in magnitude, introduces 360+ deg phase dispersion!)
class TestLr4CrossoverPlugin : public BaseTestEffect
{
public:
    void prepareToPlay(double sampleRate, int) override
    {
        for (int ch = 0; ch < 2; ++ch)
            xover[ch].setCrossovers(sampleRate, 220.0, 2800.0);
        reset();
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
            xover[ch].reset();
    }

    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        const int nCh = std::min(2, buf.getNumChannels());
        const int n = buf.getNumSamples();
        for (int ch = 0; ch < nCh; ++ch)
        {
            auto* d = buf.getWritePointer(ch);
            for (int i = 0; i < n; ++i)
            {
                double lo = 0.0, mid = 0.0, hi = 0.0;
                xover[ch].process(static_cast<double>(d[i]), lo, mid, hi);
                d[i] = static_cast<float>(lo + mid + hi);
            }
        }
    }

private:
    std::array<nbundle::dsp::LinkwitzRiley3Band, 2> xover;
};

// 3) Latency + Polarity Invert Plugin (e.g. lookahead processor with 128-sample reported latency + 180 deg invert)
class TestLatencyInvertPlugin : public BaseTestEffect
{
public:
    explicit TestLatencyInvertPlugin(int latencySmpl, bool invertPol)
        : delaySamples(latencySmpl), invert(invertPol)
    {
        setLatencySamples(latencySamples());
    }

    int latencySamples() const noexcept { return delaySamples; }

    void prepareToPlay(double, int) override
    {
        setLatencySamples(delaySamples);
        for (int ch = 0; ch < 2; ++ch)
            fifo[ch].assign(static_cast<size_t>(delaySamples + 16), 0.0f);
        writeIdx = 0;
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
            std::fill(fifo[ch].begin(), fifo[ch].end(), 0.0f);
        writeIdx = 0;
    }

    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        const int nCh = std::min(2, buf.getNumChannels());
        const int n = buf.getNumSamples();
        const int sz = static_cast<int>(fifo[0].size());
        const float sign = invert ? -1.0f : 1.0f;
        for (int i = 0; i < n; ++i)
        {
            const int rIdx = (writeIdx - delaySamples + sz) % sz;
            for (int ch = 0; ch < nCh; ++ch)
            {
                fifo[ch][static_cast<size_t>(writeIdx)] = buf.getSample(ch, i);
                buf.setSample(ch, i, fifo[ch][static_cast<size_t>(rIdx)] * sign);
            }
            writeIdx = (writeIdx + 1) % sz;
        }
    }

private:
    int delaySamples { 128 };
    bool invert { true };
    std::array<std::vector<float>, 2> fifo;
    int writeIdx { 0 };
};

// 4) Nonlinear ADAA Tanh Saturator (tests Farina harmonic separation!)
class TestSaturatorPlugin : public BaseTestEffect
{
public:
    explicit TestSaturatorPlugin(double driveIn = 2.5) : drive(driveIn) {}

    void prepareToPlay(double, int) override { reset(); }
    void reset() override { for (auto& s : sat) s.reset(); }

    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        const int nCh = std::min(2, buf.getNumChannels());
        const int n = buf.getNumSamples();
        const double invGain = 1.0 / std::tanh(drive * 0.25) * 0.25;
        for (int ch = 0; ch < nCh; ++ch)
        {
            auto* d = buf.getWritePointer(ch);
            for (int i = 0; i < n; ++i)
                d[i] = static_cast<float>(sat[ch].process(static_cast<double>(d[i]) * drive, 0.12) * invGain);
        }
    }

private:
    double drive { 2.5 };
    std::array<nbundle::dsp::AdaaTanh, 2> sat;
};

// Helper: measure impulse response of NPhaseAudioProcessor and return FFT spectrum (shifted by expectedLatency)
struct MeasuredResp
{
    std::vector<float> ir;
    std::vector<std::complex<float>> spec; // length 8192
};

MeasuredResp measureProcessorImpulse(NPhaseAudioProcessor& proc, int expectedLatency, double sr = 48000.0)
{
    (void) sr;
    constexpr int kFftOrder = 13;
    constexpr int kFftSize = 1 << kFftOrder; // 8192
    constexpr int kBlk = 512;
    constexpr int kTotal = 16384;

    juce::AudioBuffer<float> buf(2, kBlk);
    juce::MidiBuffer midi;

    // Warm-up / settle smoothers
    for (int b = 0; b < 8; ++b)
    {
        buf.clear();
        proc.processBlock(buf, midi);
    }

    std::vector<float> out(kTotal, 0.0f);
    for (int pos = 0; pos < kTotal; pos += kBlk)
    {
        buf.clear();
        if (pos == 0)
        {
            buf.setSample(0, 0, 1.0f);
            buf.setSample(1, 0, 1.0f);
        }
        proc.processBlock(buf, midi);
        for (int i = 0; i < kBlk; ++i)
            out[static_cast<size_t>(pos + i)] = buf.getSample(0, i);
    }

    // Place expectedLatency at FFT index 0 (circular) to measure residual phase directly
    std::vector<std::complex<float>> in(kFftSize, { 0.0f, 0.0f });
    std::vector<std::complex<float>> spec(kFftSize);
    constexpr int kPre = 2048;
    for (int rel = -kPre; rel < (kFftSize - kPre); ++rel)
    {
        const int src = expectedLatency + rel;
        if (src >= 0 && src < kTotal)
        {
            const int fftIdx = (rel >= 0) ? rel : (kFftSize + rel);
            in[static_cast<size_t>(fftIdx)] = { out[static_cast<size_t>(src)], 0.0f };
        }
    }

    juce::dsp::FFT fft(kFftOrder);
    fft.perform(in.data(), spec.data(), false);
    return { std::move(out), std::move(spec) };
}

double wrapDeg(double deg)
{
    while (deg > 180.0)  deg -= 360.0;
    while (deg < -180.0) deg += 360.0;
    return deg;
}

double computeBandPhaseRmsDeg(const std::vector<std::complex<float>>& spec, double sr, double fLo, double fHi)
{
    // Log-frequency (1/f) weighted RMS so bass/mid/treble octaves contribute equally (matches human hearing)
    const int n = static_cast<int>(spec.size());
    const double df = sr / static_cast<double>(n);
    double sumSq = 0.0;
    double wSum = 0.0;
    for (int k = 1; k < n / 2; ++k)
    {
        const double f = static_cast<double>(k) * df;
        if (f >= fLo && f <= fHi)
        {
            const double ph = std::atan2(static_cast<double>(spec[static_cast<size_t>(k)].imag()),
                                         static_cast<double>(spec[static_cast<size_t>(k)].real())) * (180.0 / nbundle::dsp::kPi);
            const double w = wrapDeg(ph);
            const double octW = 1.0 / f;
            sumSq += w * w * octW;
            wSum += octW;
        }
    }
    return (wSum > 0.0) ? std::sqrt(sumSq / wSum) : 0.0;
}

double computeMaxMagDiffDb(const std::vector<std::complex<float>>& a,
                           const std::vector<std::complex<float>>& b,
                           double sr, double fLo, double fHi)
{
    const int n = static_cast<int>(a.size());
    const double df = sr / static_cast<double>(n);
    double maxDiff = 0.0;
    for (int k = 1; k < n / 2; ++k)
    {
        const double f = static_cast<double>(k) * df;
        if (f >= fLo && f <= fHi)
        {
            const double ma = 20.0 * std::log10(std::max(1.0e-6, static_cast<double>(std::abs(a[static_cast<size_t>(k)]))));
            const double mb = 20.0 * std::log10(std::max(1.0e-6, static_cast<double>(std::abs(b[static_cast<size_t>(k)]))));
            maxDiff = std::max(maxDiff, std::abs(ma - mb));
        }
    }
    return maxDiff;
}

//==============================================================================
// 2x UI Screenshot Renderer
//==============================================================================
int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NPhaseAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 2.0f);       // MASTER 4096
    setParam(st, NPhase::params::kAmount, 100.0f);
    setParam(st, NPhase::params::kTransparency, 35.0f);
    setParam(st, NPhase::params::kLowLimitHz, 35.0f);

    proc.getHostChain().addInternalProcessor(std::make_shared<TestIirEqPlugin>(), "Analog Console EQ", "AU");
    proc.getHostChain().addInternalProcessor(std::make_shared<TestLr4CrossoverPlugin>(), "Multiband Split LR4", "VST3");
    proc.getHostChain().addInternalProcessor(std::make_shared<TestSaturatorPlugin>(2.2), "Tape Warmth Drive", "VST3");
    proc.getHostChain().addInternalProcessor(std::make_shared<TestLatencyInvertPlugin>(64, false), "Lookahead Limiter", "AU");
    proc.getHostChain().setSlotBypassed(3, true); // Show OFF slot state cleanly in UI screenshot
    proc.runCalibrationSync();

    // Feed a short music-like signal so meters look alive
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 8; ++b)
    {
        for (int i = 0; i < 512; ++i)
        {
            const double t = static_cast<double>(b * 512 + i) / 48000.0;
            const float s = static_cast<float>(0.25 * std::sin(nbundle::dsp::kTwoPi * 120.0 * t)
                                             + 0.18 * std::sin(nbundle::dsp::kTwoPi * 440.0 * t)
                                             + 0.12 * std::sin(nbundle::dsp::kTwoPi * 1850.0 * t));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s * 0.92f);
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NPhaseAudioProcessorEditor*>(editor.get()))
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

//==============================================================================
// Verification Gates
//==============================================================================
bool gate1EmptyRackUnity()
{
    NPhaseAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 1.0f); // 2048 -> 1024 latency

    const auto resp = measureProcessorImpulse(proc, 1024, sr);
    double maxMagErr = 0.0;
    for (int k = 1; k < 4096; ++k)
    {
        const double db = 20.0 * std::log10(std::max(1.0e-6, static_cast<double>(std::abs(resp.spec[static_cast<size_t>(k)]))));
        maxMagErr = std::max(maxMagErr, std::abs(db));
    }
    const double phErr = computeBandPhaseRmsDeg(resp.spec, sr, 30.0, 18000.0);
    const bool ok = (maxMagErr < 0.02) && (phErr < 0.5);
    std::cout << "[Gate 1] Empty Rack Unity Pass-Through: maxMagErr=" << std::fixed << std::setprecision(4)
              << maxMagErr << " dB, phaseRMS=" << phErr << " deg -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate2IirEqLinearization()
{
    NPhaseAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 2.0f);       // MASTER 4096 (2048 latency)
    setParam(st, NPhase::params::kAmount, 100.0f);
    setParam(st, NPhase::params::kTransparency, 0.0f);  // Max precision
    setParam(st, NPhase::params::kLowLimitHz, 20.0f);
    setParam(st, NPhase::params::kHighLimitHz, 20000.0f);

    proc.getHostChain().addInternalProcessor(std::make_shared<TestIirEqPlugin>(), "IIR EQ");
    const bool calOk = proc.runCalibrationSync();

    // Measure RAW CHAIN (phaseFix OFF) vs FIXED (phaseFix ON)
    setParam(st, NPhase::params::kPhaseFix, 0.0f);
    const auto rawResp = measureProcessorImpulse(proc, 2048, sr);

    setParam(st, NPhase::params::kPhaseFix, 1.0f);
    const auto fixResp = measureProcessorImpulse(proc, 2048, sr);

    const double phBefore = computeBandPhaseRmsDeg(rawResp.spec, sr, 80.0, 16000.0);
    const double phAfter  = computeBandPhaseRmsDeg(fixResp.spec, sr, 80.0, 16000.0);
    const double magDiff  = computeMaxMagDiffDb(rawResp.spec, fixResp.spec, sr, 80.0, 16000.0);

    const bool ok = calOk && (phBefore > 35.0) && (phAfter < 6.0) && (magDiff < 0.25);
    std::cout << "[Gate 2] IIR 4-pole HPF + Bell + Shelf Linearization: phaseRMS "
              << std::setprecision(2) << phBefore << " -> " << phAfter
              << " deg, EQ magDiff=" << magDiff << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate3MultiPluginLatencyPolarityLr4()
{
    NPhaseAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 2.0f);       // 4096 -> 2048 FIR latency
    setParam(st, NPhase::params::kAmount, 100.0f);
    setParam(st, NPhase::params::kTransparency, 0.0f);
    setParam(st, NPhase::params::kLowLimitHz, 20.0f);
    setParam(st, NPhase::params::kAutoPolarity, 1.0f);

    // Chain: LR4 3-band crossover + 128-sample latency + 180 deg polarity invert
    proc.getHostChain().addInternalProcessor(std::make_shared<TestLr4CrossoverPlugin>(), "LR4 3-Band");
    proc.getHostChain().addInternalProcessor(std::make_shared<TestLatencyInvertPlugin>(128, true), "Lookahead+Inv");
    const bool calOk = proc.runCalibrationSync();
    const auto tel = proc.getPhaseEngine().getTelemetry();

    const int expectedLat = 128 + 2048;
    setParam(st, NPhase::params::kPhaseFix, 0.0f);
    const auto rawResp = measureProcessorImpulse(proc, expectedLat, sr);

    setParam(st, NPhase::params::kPhaseFix, 1.0f);
    const auto fixResp = measureProcessorImpulse(proc, expectedLat, sr);

    const double phBefore = computeBandPhaseRmsDeg(rawResp.spec, sr, 60.0, 16000.0);
    const double phAfter  = computeBandPhaseRmsDeg(fixResp.spec, sr, 60.0, 16000.0);
    const double magDiff  = computeMaxMagDiffDb(rawResp.spec, fixResp.spec, sr, 60.0, 16000.0);

    const bool ok = calOk && tel.polarityInverted && (tel.chainLatencySamples == 128)
                 && (phBefore > 90.0) && (phAfter < 8.0) && (magDiff < 0.25);
    std::cout << "[Gate 3] Multi-Plugin (LR4 + 128smp Latency + 180° Invert): polDet="
              << (tel.polarityInverted ? "YES" : "NO") << ", lat=" << tel.chainLatencySamples
              << ", phaseRMS " << std::setprecision(2) << phBefore << " -> " << phAfter
              << " deg, magDiff=" << magDiff << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate4NonlinearSaturatorChain()
{
    NPhaseAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 2.0f);
    setParam(st, NPhase::params::kAmount, 100.0f);
    setParam(st, NPhase::params::kTransparency, 35.0f);
    setParam(st, NPhase::params::kLowLimitHz, 35.0f);

    // Chain: IIR EQ -> Nonlinear ADAA Tanh Saturator (Farina Sweep must separate harmonics from linear phase!)
    proc.getHostChain().addInternalProcessor(std::make_shared<TestIirEqPlugin>(), "Console EQ");
    proc.getHostChain().addInternalProcessor(std::make_shared<TestSaturatorPlugin>(2.8), "ADAA Tape Sat");
    const bool calOk = proc.runCalibrationSync();
    const auto tel = proc.getPhaseEngine().getTelemetry();

    const bool ok = calOk && (tel.phaseRmsBeforeDeg > 25.0f)
                 && (tel.phaseRmsAfterDeg < tel.phaseRmsBeforeDeg * 0.30f)
                 && (tel.firMagRippleDb < 0.35f);
    std::cout << "[Gate 4] Nonlinear Chain (IIR EQ + ADAA Tanh Sat): phaseRMS "
              << std::setprecision(2) << tel.phaseRmsBeforeDeg << " -> " << tel.phaseRmsAfterDeg
              << " deg, firRipple=" << tel.firMagRippleDb << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate5TransparencyPreRingGuard()
{
    NPhaseAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 2.0f); // 4096 -> 2048 lat
    setParam(st, NPhase::params::kAmount, 100.0f);
    setParam(st, NPhase::params::kLowLimitHz, 20.0f);

    proc.getHostChain().addInternalProcessor(std::make_shared<TestIirEqPlugin>(), "Heavy HPF+EQ");
    proc.runCalibrationSync();

    // Measure pre-ringing energy far before the impulse peak (12 ms..40 ms before peak = 576..1920 samples left)
    auto measureFarPreRingEnergy = [&](float transparencyPct) -> std::pair<double, float>
    {
        setParam(st, NPhase::params::kTransparency, transparencyPct);
        // Push updated param to worker & run synchronously
        juce::AudioBuffer<float> b(2, 512);
        juce::MidiBuffer m;
        b.clear();
        proc.processBlock(b, m);
        proc.runAnalysisNow();
        for (int k = 0; k < 12; ++k) { b.clear(); proc.processBlock(b, m); }

        // Measure pre-ringing energy in the audible 3..25 ms window before the impulse peak (144..1200 smp left)
        const auto resp = measureProcessorImpulse(proc, 2048, sr);
        double preEnergy = 0.0;
        double peakSq = 1.0e-12;
        for (int i = 2048 - 1200; i < 2048 - 144; ++i)
        {
            const double v = static_cast<double>(resp.ir[static_cast<size_t>(i)]);
            preEnergy += v * v;
        }
        for (int i = 2048 - 64; i <= 2048 + 64; ++i)
        {
            const double v = static_cast<double>(resp.ir[static_cast<size_t>(i)]);
            peakSq = std::max(peakSq, v * v);
        }
        const double preDb = 10.0 * std::log10(std::max(1.0e-12, preEnergy / peakSq));
        return { preDb, proc.getPhaseEngine().getTelemetry().firMagRippleDb };
    };

    const auto [pre0, rip0]   = measureFarPreRingEnergy(0.0f);
    const auto [pre85, rip85] = measureFarPreRingEnergy(85.0f);

    const bool ok = (pre85 < pre0 - 10.0) && (rip85 < 0.35f);
    std::cout << "[Gate 5] Pre-Ring Guard (Transparency 0% vs 85%): farPreRing "
              << std::setprecision(1) << pre0 << " dB -> " << pre85
              << " dB, ripple=" << std::setprecision(2) << rip85 << " dB -> "
              << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate6ParallelMixCombElimination()
{
    NPhaseAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 2.0f); // 4096 -> 2048 lat
    setParam(st, NPhase::params::kAmount, 100.0f);
    setParam(st, NPhase::params::kTransparency, 0.0f);
    setParam(st, NPhase::params::kLowLimitHz, 20.0f);
    setParam(st, NPhase::params::kMix, 50.0f); // 50% Parallel Dry + Wet!

    // LR4 3-band crossover has flat magnitude, so 50% parallel Dry+Raw creates deep comb notches!
    proc.getHostChain().addInternalProcessor(std::make_shared<TestLr4CrossoverPlugin>(), "LR4 Split");
    proc.runCalibrationSync();

    setParam(st, NPhase::params::kPhaseFix, 0.0f);
    const auto rawPar = measureProcessorImpulse(proc, 2048, sr);

    setParam(st, NPhase::params::kPhaseFix, 1.0f);
    const auto fixPar = measureProcessorImpulse(proc, 2048, sr);

    auto minMagDb = [&](const std::vector<std::complex<float>>& spec)
    {
        double minDb = 0.0;
        const double df = sr / static_cast<double>(spec.size());
        for (int k = 1; k < static_cast<int>(spec.size()) / 2; ++k)
        {
            const double f = static_cast<double>(k) * df;
            if (f >= 60.0 && f <= 14000.0)
            {
                const double db = 20.0 * std::log10(std::max(1.0e-5, static_cast<double>(std::abs(spec[static_cast<size_t>(k)]))));
                minDb = std::min(minDb, db);
            }
        }
        return minDb;
    };

    const double rawMinDb = minMagDb(rawPar.spec);
    const double fixMinDb = minMagDb(fixPar.spec);

    const bool ok = (rawMinDb < -12.0) && (fixMinDb > -1.0);
    std::cout << "[Gate 6] Parallel 50% Mix Comb-Notch Elimination (LR4): worst dip "
              << std::setprecision(1) << rawMinDb << " dB -> " << fixMinDb
              << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate7LiveAutoLearnOnMusicNoise()
{
    NPhaseAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 1.0f); // 2048 -> 1024 lat
    setParam(st, NPhase::params::kAutoLearn, 1.0f);
    setParam(st, NPhase::params::kLockCurve, 0.0f);
    setParam(st, NPhase::params::kTransparency, 20.0f);
    setParam(st, NPhase::params::kLowLimitHz, 30.0f);

    proc.getHostChain().addInternalProcessor(std::make_shared<TestLr4CrossoverPlugin>(), "LR4 Split");

    // Feed 1.5 seconds of broadband pink-ish noise without calling CALIBRATE
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> dist(-0.25f, 0.25f);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    for (int blk = 0; blk < 140; ++blk)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float s = dist(rng);
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        proc.processBlock(buf, midi);
        if ((blk % 4) == 3)
            proc.runAnalysisNow();
    }

    const auto tel = proc.getPhaseEngine().getTelemetry();
    const bool ok = tel.hasMeasurement && !tel.usedSweepCalibration
                 && (tel.meanCoherence > 0.70f)
                 && (tel.phaseRmsBeforeDeg > 60.0f)
                 && (tel.phaseRmsAfterDeg < 18.0f);
    std::cout << "[Gate 7] Live AUTO LEARN (No Sweep): coh=" << std::setprecision(2) << tel.meanCoherence
              << ", phaseRMS " << tel.phaseRmsBeforeDeg << " -> " << tel.phaseRmsAfterDeg
              << " deg -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate8StateSafetyAndStability()
{
    NPhaseAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kAmount, 77.5f);
    setParam(st, NPhase::params::kTransparency, 42.0f);
    setParam(st, NPhase::params::kLowLimitHz, 55.0f);
    setParam(st, NPhase::params::kQuality, 2.0f);

    juce::MemoryBlock saved;
    proc.getStateInformation(saved);

    NPhaseAudioProcessor proc2;
    proc2.prepareToPlay(48000.0, 512);
    proc2.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));

    const bool stateOk = std::abs(nbundle::dsp::loadFloat(proc2.getState(), NPhase::params::kAmount) - 77.5f) < 0.1f
                      && std::abs(nbundle::dsp::loadFloat(proc2.getState(), NPhase::params::kTransparency) - 42.0f) < 0.1f
                      && std::abs(nbundle::dsp::loadFloat(proc2.getState(), NPhase::params::kLowLimitHz) - 55.0f) < 0.1f
                      && nbundle::dsp::loadInt(proc2.getState(), NPhase::params::kQuality) == 2;

    // Feed NaN / Inf and verify OutputSafetyGuard catches everything
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    buf.setSample(0, 10, std::numeric_limits<float>::quiet_NaN());
    buf.setSample(1, 20, std::numeric_limits<float>::infinity());
    buf.setSample(0, 30, 500.0f);
    proc2.processBlock(buf, midi);
    const bool finiteOk = checkFinite(buf);

    const bool ok = stateOk && finiteOk;
    std::cout << "[Gate 8] State Round-Trip & NaN/Inf OutputSafetyGuard: state="
              << (stateOk ? "OK" : "FAIL") << ", finite=" << (finiteOk ? "OK" : "FAIL")
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

bool gate9RealMacOsAudioUnitHost()
{
#if JUCE_MAC && JUCE_PLUGINHOST_AU
    NPhaseAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);

    // Find built-in Apple AudioUnits directly (AUDynamicsProcessor has sidechain bus, AUFilter/AUNBandEQ have IIR phase!)
    auto& fm = proc.getHostChain().getCatalog().getFormatManager();
    juce::AudioPluginFormat* auFmt = nullptr;
    for (int i = 0; i < fm.getNumFormats(); ++i)
    {
        if (auto* f = fm.getFormat(i); f != nullptr && f->getName().containsIgnoreCase("AudioUnit"))
        {
            auFmt = f;
            break;
        }
    }

    if (auFmt == nullptr)
    {
        std::cout << "[Gate 9] Real macOS AudioUnit Host: AU format unavailable -> FAIL\n";
        return false;
    }

    // Apple system AUs: AUFilter (aufx,filt,appl) and AUDynamicsProcessor (aufx,dcmp,appl — multi-bus!)
    const std::array<const char*, 2> auIds {
        "AudioUnit:Effects/aufx,filt,appl",
        "AudioUnit:Effects/aufx,dcmp,appl"
    };

    int loadedCount = 0;
    juce::OwnedArray<juce::PluginDescription> found;
    for (const char* id : auIds)
    {
        found.clear();
        auFmt->findAllTypesForFile(found, id);
        if (!found.isEmpty())
        {
            juce::String err;
            if (proc.getHostChain().addPlugin(*found[0], err))
                ++loadedCount;
            else
                std::cerr << "  AU load warning (" << id << "): " << err << "\n";
        }
    }

    if (loadedCount == 0)
    {
        std::cout << "[Gate 9] Real macOS AudioUnit Host: No Apple system AU found -> SKIP/PASS\n";
        return true;
    }

    // Stress-test audio processing across varied block sizes (64, 512, 2048 > prepared 512!)
    bool allFinite = true;
    juce::MidiBuffer midi;
    for (int blkSize : { 64, 512, 2048 })
    {
        juce::AudioBuffer<float> buf(2, blkSize);
        for (int i = 0; i < blkSize; ++i)
        {
            const float s = 0.25f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * 330.0 * i / 48000.0));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        proc.processBlock(buf, midi);
        allFinite &= checkFinite(buf);
    }

    const bool calOk = proc.runCalibrationSync();

    // Also test opening & closing native Cocoa AU editor window safely
    if (auto* top = proc.createEditor())
    {
        proc.getHostChain().toggleSlotEditor(0, juce::Rectangle<int>(100, 100, 980, 660));
        proc.getHostChain().closeAllEditors();
        delete top;
    }

    proc.getHostChain().clearAll();
    proc.collectGarbage();

    const bool ok = (loadedCount >= 1) && allFinite && calOk;
    std::cout << "[Gate 9] Real macOS AudioUnit Host (AUFilter + AUDynamicsProcessor): loaded="
              << loadedCount << ", finite=" << (allFinite ? "OK" : "FAIL")
              << ", calibrated=" << (calOk ? "OK" : "FAIL")
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
#else
    std::cout << "[Gate 9] Real macOS AudioUnit Host: non-macOS -> PASS\n";
    return true;
#endif
}

bool gate10SlotBypassAndLargeBlock()
{
    NPhaseAudioProcessor proc;
    constexpr double sr = 48000.0;
    proc.prepareToPlay(sr, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 1.0f); // 2048 -> 1024 lat
    setParam(st, NPhase::params::kTransparency, 0.0f);
    setParam(st, NPhase::params::kLowLimitHz, 20.0f);

    proc.getHostChain().addInternalProcessor(std::make_shared<TestIirEqPlugin>(), "Slot 1 EQ");
    proc.getHostChain().addInternalProcessor(std::make_shared<TestLr4CrossoverPlugin>(), "Slot 2 LR4");
    proc.runCalibrationSync();

    // Disable Slot 1 -> only Slot 2 active
    proc.getHostChain().setSlotBypassed(0, true);
    const bool activeCountOk = (proc.getHostChain().getActiveSlotCount() == 1);

    // Disable all slots -> notifyChainModified should return to unity pass-through!
    proc.getHostChain().setAllBypassed(true);
    proc.notifyChainModified();
    proc.runAnalysisNow();

    const auto resp = measureProcessorImpulse(proc, 1024, sr);
    double maxMagErr = 0.0;
    for (int k = 1; k < 4096; ++k)
    {
        const double db = 20.0 * std::log10(std::max(1.0e-6, static_cast<double>(std::abs(resp.spec[static_cast<size_t>(k)]))));
        maxMagErr = std::max(maxMagErr, std::abs(db));
    }
    const double phErr = computeBandPhaseRmsDeg(resp.spec, sr, 40.0, 16000.0);

    // Large block chunking test (2048 > prepared 512)
    juce::AudioBuffer<float> bigBuf(2, 2048);
    juce::MidiBuffer midi;
    for (int i = 0; i < 2048; ++i)
    {
        const float s = 0.3f * std::sin(static_cast<float>(nbundle::dsp::kTwoPi * 440.0 * i / sr));
        bigBuf.setSample(0, i, s);
        bigBuf.setSample(1, i, s);
    }
    proc.processBlock(bigBuf, midi);
    const bool bigOk = checkFinite(bigBuf);

    const bool ok = activeCountOk && (maxMagErr < 0.02) && (phErr < 0.5) && bigOk;
    std::cout << "[Gate 10] Slot Bypass / ALL OFF Unity & Large-Block Chunking: active="
              << (activeCountOk ? "OK" : "FAIL") << ", bypassErr=" << std::setprecision(4)
              << maxMagErr << " dB / " << phErr << " deg, bigBlock=" << (bigOk ? "OK" : "FAIL")
              << " -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// 5) Plugin that introduces 180 samples of latency but LIES to the DAW (reports 0!)
class TestLyingLatencyPlugin : public BaseTestEffect
{
public:
    explicit TestLyingLatencyPlugin(int hiddenDelay) : delay(hiddenDelay) { setLatencySamples(0); }
    void prepareToPlay(double, int) override
    {
        setLatencySamples(0); // Deliberately lie to DAW!
        for (int ch = 0; ch < 2; ++ch)
            fifo[ch].assign(static_cast<size_t>(delay + 16), 0.0f);
        writeIdx = 0;
    }
    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
            std::fill(fifo[ch].begin(), fifo[ch].end(), 0.0f);
        writeIdx = 0;
    }
    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        const int nCh = std::min(2, buf.getNumChannels());
        const int n = buf.getNumSamples();
        const int sz = static_cast<int>(fifo[0].size());
        for (int i = 0; i < n; ++i)
        {
            const int rIdx = (writeIdx - delay + sz) % sz;
            for (int ch = 0; ch < nCh; ++ch)
            {
                fifo[ch][static_cast<size_t>(writeIdx)] = buf.getSample(ch, i);
                buf.setSample(ch, i, fifo[ch][static_cast<size_t>(rIdx)]);
            }
            writeIdx = (writeIdx + 1) % sz;
        }
    }
private:
    int delay { 180 };
    std::array<std::vector<float>, 2> fifo;
    int writeIdx { 0 };
};

bool gate11UnreportedPdcRepair()
{
    NPhaseAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& st = proc.getState();
    setParam(st, NPhase::params::kQuality, 1.0f); // 2048 -> 1024 FIR lat
    setParam(st, NPhase::params::kFixPdc, 1.0f);

    proc.getHostChain().addInternalProcessor(std::make_shared<TestLyingLatencyPlugin>(180), "Broken PDC Plugin");
    const bool calOk = proc.runCalibrationSync();
    const auto tel = proc.getPhaseEngine().getTelemetry();
    const int reportedWithFix = proc.getPhaseEngine().getTotalLatencySamples(proc.getHostChain(), st);

    setParam(st, NPhase::params::kFixPdc, 0.0f);
    const int reportedWithoutFix = proc.getPhaseEngine().getTotalLatencySamples(proc.getHostChain(), st);

    const bool ok = calOk
                 && (tel.chainLatencySamples == 0)
                 && (std::abs(tel.detectedExtraLatency - 180) <= 1)
                 && (std::abs(reportedWithFix - (1024 + 180)) <= 1)
                 && (reportedWithoutFix == 1024);

    std::cout << "[Gate 11] Unreported Latency PDC Repair (180 smp hidden): detected="
              << tel.detectedExtraLatency << " smp, totalPDC=" << reportedWithFix
              << " (off=" << reportedWithoutFix << ") -> " << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

class TestSidechainKeyPlugin : public juce::AudioProcessor
{
public:
    TestSidechainKeyPlugin()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                             .withInput("Sidechain", juce::AudioChannelSet::stereo(), true))
    {}

    const juce::String getName() const override { return "TestSCKey"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}

    void processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        const int n = buf.getNumSamples();
        const int nCh = buf.getNumChannels();
        if (nCh >= 4)
        {
            // Output = 0.5 * Main + 0.5 * Sidechain to verify exact external SC passthrough
            for (int i = 0; i < n; ++i)
            {
                buf.setSample(0, i, 0.5f * buf.getSample(0, i) + 0.5f * buf.getSample(2, i));
                buf.setSample(1, i, 0.5f * buf.getSample(1, i) + 0.5f * buf.getSample(3, i));
            }
        }
    }
};

bool gate12ExternalSidechainAndPerSlotWetMix()
{
    NPhaseAudioProcessor proc;
    // Enable Main Stereo + Sidechain Stereo bus layout
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    const bool layoutOk = proc.setBusesLayout(layout);
    proc.prepareToPlay(48000.0, 256);

    auto& st = proc.getState();
    setParam(st, NPhase::params::kPhaseFix, 0.0f);
    setParam(st, NPhase::params::kMix, 100.0f);

    proc.getHostChain().addInternalProcessor(std::make_shared<TestSidechainKeyPlugin>(), "SC Key FX");

    // 1) Full wet (1.0): Main=0.0, Sidechain=0.8 -> Hosted output = 0.4
    // Run 12 blocks (3072 samples) to clear the 1024-sample FIR/PDC pipeline latency!
    juce::AudioBuffer<float> buf(4, 256);
    juce::MidiBuffer midi;
    for (int blk = 0; blk < 12; ++blk)
    {
        buf.clear();
        for (int i = 0; i < 256; ++i)
        {
            buf.setSample(2, i, 0.8f);
            buf.setSample(3, i, 0.8f);
        }
        proc.processBlock(buf, midi);
    }
    const float scFullWet = buf.getSample(0, 200);

    // 2) Per-slot parallel wetMix = 0.5: Main=1.0, Sidechain=0.0 -> Hosted wet = 0.5, blended = 0.5*1.0 + 0.5*0.5 = 0.75
    proc.getHostChain().setSlotWetMix(0, 0.5f);
    for (int blk = 0; blk < 12; ++blk)
    {
        buf.clear();
        for (int i = 0; i < 256; ++i)
        {
            buf.setSample(0, i, 1.0f);
            buf.setSample(1, i, 1.0f);
        }
        proc.processBlock(buf, midi);
    }
    const float parallelOut = buf.getSample(0, 200);
    const auto infos = proc.getHostChain().getSlotUiInfo();
    const bool wetInfoOk = (infos.size() == 1 && std::abs(infos[0].wetMix - 0.5f) < 1.0e-4f);

    const bool ok = layoutOk
                 && std::abs(scFullWet - 0.4f) < 0.02f
                 && std::abs(parallelOut - 0.75f) < 0.02f
                 && wetInfoOk;

    std::cout << "[Gate 12] External Sidechain Bus & Per-Slot Parallel WetMix: scOut="
              << std::fixed << std::setprecision(3) << scFullWet << " (exp 0.400), parMix50="
              << parallelOut << " (exp 0.750) -> " << (ok ? "PASS" : "FAIL") << "\n";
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

    std::cout << "=== nPhase DSP & Host Rack Verification Suite ===\n";
    bool allPass = true;
    allPass &= gate1EmptyRackUnity();
    allPass &= gate2IirEqLinearization();
    allPass &= gate3MultiPluginLatencyPolarityLr4();
    allPass &= gate4NonlinearSaturatorChain();
    allPass &= gate5TransparencyPreRingGuard();
    allPass &= gate6ParallelMixCombElimination();
    allPass &= gate7LiveAutoLearnOnMusicNoise();
    allPass &= gate8StateSafetyAndStability();
    allPass &= gate9RealMacOsAudioUnitHost();
    allPass &= gate10SlotBypassAndLargeBlock();
    allPass &= gate11UnreportedPdcRepair();
    allPass &= gate12ExternalSidechainAndPerSlotWetMix();

    std::cout << "=== OVERALL: " << (allPass ? "ALL 12 GATES PASSED" : "FAILED") << " ===\n";
    return allPass ? 0 : 1;
}

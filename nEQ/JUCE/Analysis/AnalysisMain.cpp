#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NEQProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
class DummyAudioProcessor : public juce::AudioProcessor
{
public:
    DummyAudioProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true))
        , apvts(*this, nullptr, "neq_params", NEQ::params::createLayout())
    {}

    const juce::String getName() const override { return "DummyNEQ"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}

    juce::AudioProcessorValueTreeState apvts;
};

void setParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

double measureSineGainDb(NEQ::Processor& dsp, juce::AudioProcessorValueTreeState& state,
                         double sampleRate, double freqHz, double ampLinear = 0.25)
{
    constexpr int blockSize = 512;
    const int totalSamples = static_cast<int>(sampleRate * 0.6); // 600 ms
    const int settleSamples = static_cast<int>(sampleRate * 0.3);

    juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32>(blockSize), 2 };
    dsp.prepare(spec);

    juce::AudioBuffer<float> buf(2, blockSize);
    double phase = 0.0;
    const double inc = 2.0 * juce::MathConstants<double>::pi * freqHz / sampleRate;
    double inPow = 0.0, outPow = 0.0;
    int count = 0;

    for (int offset = 0; offset < totalSamples; offset += blockSize)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const float s = static_cast<float>(ampLinear * std::sin(phase));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
            phase += inc;
            if (offset + i >= settleSamples)
                inPow += static_cast<double>(s) * static_cast<double>(s);
        }

        dsp.process(buf, state, nullptr, true);

        for (int i = 0; i < blockSize; ++i)
        {
            if (offset + i >= settleSamples)
            {
                const double y = static_cast<double>(buf.getSample(0, i));
                outPow += y * y;
                ++count;
            }
        }
    }

    if (count == 0 || inPow <= 1.0e-18)
        return -120.0;
    return 10.0 * std::log10(std::max(1.0e-18, outPow / inPow));
}

struct ToneMetrics
{
    double dcOffsetDb { -140.0 };
    double rmsDb { -140.0 };
};

ToneMetrics measureDcAndLevel(NEQ::Processor& dsp, juce::AudioProcessorValueTreeState& state,
                              double sampleRate, double freqHz, double ampLinear)
{
    constexpr int blockSize = 512;
    const int totalSamples = static_cast<int>(sampleRate * 0.5);
    const int settleSamples = static_cast<int>(sampleRate * 0.2);

    juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32>(blockSize), 2 };
    dsp.prepare(spec);

    juce::AudioBuffer<float> buf(2, blockSize);
    double phase = 0.0;
    const double inc = 2.0 * juce::MathConstants<double>::pi * freqHz / sampleRate;
    double sum = 0.0, sqSum = 0.0;
    int count = 0;

    for (int offset = 0; offset < totalSamples; offset += blockSize)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const float s = static_cast<float>(ampLinear * std::sin(phase));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
            phase += inc;
        }
        dsp.process(buf, state, nullptr, true);
        for (int i = 0; i < blockSize; ++i)
        {
            if (offset + i >= settleSamples)
            {
                const double y = static_cast<double>(buf.getSample(0, i));
                sum += y;
                sqSum += y * y;
                ++count;
            }
        }
    }

    ToneMetrics m;
    if (count > 0)
    {
        const double dc = std::abs(sum / static_cast<double>(count));
        const double rms = std::sqrt(sqSum / static_cast<double>(count));
        m.dcOffsetDb = 20.0 * std::log10(std::max(1.0e-9, dc));
        m.rmsDb = 20.0 * std::log10(std::max(1.0e-9, rms));
    }
    return m;
}
} // namespace

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    if (argc >= 3 && std::string(argv[1]) == "--screenshot")
    {
        NEQAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        proc.setCurrentProgram(2); // "Dynamic Master Polish" — rich mastering + dynamic EQ curve

        // Feed pink-like multi-sine signal so RTA, Dynamic EQ meters, and LED meters are alive
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double ph[6] {};
        const double freqs[6] { 55.0, 140.0, 320.0, 1100.0, 2900.0, 9500.0 };
        const double amps[6]  { 0.22, 0.18, 0.16, 0.12, 0.14, 0.09 };
        for (int blk = 0; blk < 24; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                double s = 0.0;
                for (int k = 0; k < 6; ++k)
                {
                    s += amps[k] * std::sin(ph[k]);
                    ph[k] += 2.0 * juce::MathConstants<double>::pi * freqs[k] / 48000.0;
                }
                buf.setSample(0, i, static_cast<float>(s));
                buf.setSample(1, i, static_cast<float>(s * 0.96));
            }
            proc.processBlock(buf, midi);
        }

        std::unique_ptr<NEQAudioProcessorEditor> editor(new NEQAudioProcessorEditor(proc));
        editor->setBounds(0, 0, editor->getWidth(), editor->getHeight());
        editor->refreshVisualsNow();
        juce::Image img(juce::Image::ARGB, editor->getWidth() * 2, editor->getHeight() * 2, true, juce::SoftwareImageType());
        {
            juce::Graphics g(img);
            g.addTransform(juce::AffineTransform::scale(2.0f));
            editor->paintEntireComponent(g, false);
        }
        juce::File outFile(argv[2]);
        outFile.getParentDirectory().createDirectory();
        outFile.deleteFile();
        juce::FileOutputStream fos(outFile);
        if (fos.openedOk())
        {
            juce::PNGImageFormat png;
            png.writeImageToStream(img, fos);
            std::cout << "Saved UI screenshot to " << outFile.getFullPathName() << "\n";
            return 0;
        }
        std::cerr << "Failed to write screenshot\n";
        return 1;
    }

    int failures = 0;

    std::cout << "=== nEQ Offline DSP Analysis & QA Harness ===\n\n";

    // 1. Frequency Accuracy Test (30 Hz LF, 1 kHz LMF, 16 kHz HF @ 44.1 kHz) in MIN, NAT, LIN
    for (int phaseMode = 0; phaseMode < 3; ++phaseMode)
    {
        DummyAudioProcessor host;
        NEQ::Processor dsp;
        setParam(host.apvts, NEQ::params::eqModel, 0.0f);
        setParam(host.apvts, NEQ::params::phaseMode, static_cast<float>(phaseMode));
        setParam(host.apvts, NEQ::params::oversampling, phaseMode == 0 ? 0.0f : 1.0f);

        // LF +6 dB shelf at 80 Hz -> check at 30 Hz (should be ~+5.5 to +6.2 dB)
        setParam(host.apvts, "lfFreq", 80.0f);
        setParam(host.apvts, "lfGain", 6.0f);
        const double lf30 = measureSineGainDb(dsp, host.apvts, 44100.0, 30.0);
        setParam(host.apvts, "lfGain", 0.0f);

        // LMF +6 dB peak at 1000 Hz Q=2.0 -> check at 1000 Hz (should be ~+6.0 dB)
        setParam(host.apvts, "lmfFreq", 1000.0f);
        setParam(host.apvts, "lmfQ", 2.0f);
        setParam(host.apvts, "lmfGain", 6.0f);
        const double mid1k = measureSineGainDb(dsp, host.apvts, 44100.0, 1000.0);
        setParam(host.apvts, "lmfGain", 0.0f);

        // HF +6 dB shelf at 10 kHz -> check at 16 kHz @ 44.1 kHz (cramping-free should be > +4.5 dB!)
        setParam(host.apvts, "hfFreq", 10000.0f);
        setParam(host.apvts, "hfGain", 6.0f);
        const double hf16k = measureSineGainDb(dsp, host.apvts, 44100.0, 16000.0);

        const bool ok = (lf30 > 4.5 && lf30 < 6.8) && (std::abs(mid1k - 6.0) < 0.35) && (hf16k > 4.5 && hf16k < 6.8);
        std::cout << "[Phase " << NEQ::params::kPhaseModeNames[static_cast<size_t>(phaseMode)] << "] "
                  << "LF@30Hz=" << std::fixed << std::setprecision(2) << lf30 << " dB, "
                  << "Peak@1kHz=" << mid1k << " dB, "
                  << "HF@16kHz=" << hf16k << " dB  -> " << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 2. Dynamic EQ Cut & Expand Verification
    {
        DummyAudioProcessor host;
        NEQ::Processor dsp;
        setParam(host.apvts, NEQ::params::phaseMode, 0.0f);
        setParam(host.apvts, NEQ::params::oversampling, 0.0f);
        setParam(host.apvts, "hmfFreq", 3000.0f);
        setParam(host.apvts, "hmfQ", 1.5f);
        setParam(host.apvts, "hmfGain", 0.0f);
        setParam(host.apvts, "hmfDynThresh", -18.0f);
        setParam(host.apvts, "hmfDynRange", -6.0f);

        const double quietCut = measureSineGainDb(dsp, host.apvts, 48000.0, 3000.0, 0.02); // -34 dBFS
        const double loudCut  = measureSineGainDb(dsp, host.apvts, 48000.0, 3000.0, 0.50); // -6 dBFS

        setParam(host.apvts, "hmfDynRange", 6.0f);
        const double loudExp  = measureSineGainDb(dsp, host.apvts, 48000.0, 3000.0, 0.50);

        const bool ok = (std::abs(quietCut) < 0.35) && (loudCut < -3.0) && (loudExp > 3.0);
        std::cout << "[Dynamic EQ] Quiet=" << quietCut << " dB, LoudCut=" << loudCut
                  << " dB, LoudExpand=" << loudExp << " dB  -> " << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 3. Analog Topologies DC-Offset Check (all 6 models @ Drive=65%)
    {
        bool allDcOk = true;
        for (int m = 0; m < NEQ::params::kEqModelCount; ++m)
        {
            DummyAudioProcessor host;
            NEQ::Processor dsp;
            setParam(host.apvts, NEQ::params::eqModel, static_cast<float>(m));
            setParam(host.apvts, NEQ::params::drive, 65.0f);
            setParam(host.apvts, NEQ::params::oversampling, 1.0f);
            const auto metrics = measureDcAndLevel(dsp, host.apvts, 48000.0, 1000.0, 0.5);
            const bool ok = metrics.dcOffsetDb < -65.0;
            if (!ok) allDcOk = false;
            std::cout << "[Topology " << NEQ::params::kEqModelNames[static_cast<size_t>(m)]
                      << "] DC=" << metrics.dcOffsetDb << " dBFS, RMS=" << metrics.rmsDb
                      << " dBFS -> " << (ok ? "PASS" : "FAIL") << "\n";
        }
        if (!allDcOk) ++failures;
    }

    // 4. Latency-Aligned DELTA Null Test (MIN & LIN)
    for (int pm : { 0, 2 })
    {
        DummyAudioProcessor host;
        NEQ::Processor dsp;
        setParam(host.apvts, NEQ::params::eqModel, 0.0f);
        setParam(host.apvts, NEQ::params::phaseMode, static_cast<float>(pm));
        setParam(host.apvts, NEQ::params::oversampling, 0.0f);
        setParam(host.apvts, NEQ::params::delta, 1.0f);

        const auto metrics = measureDcAndLevel(dsp, host.apvts, 48000.0, 1000.0, 0.5);
        const bool ok = metrics.rmsDb < -70.0;
        std::cout << "[DELTA Null " << NEQ::params::kPhaseModeNames[static_cast<size_t>(pm)]
                  << "] Residual=" << metrics.rmsDb << " dBFS -> " << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 5. Stereo Linked Auto-Gain Image Stability
    {
        DummyAudioProcessor host;
        NEQ::Processor dsp;
        setParam(host.apvts, NEQ::params::autoGain, 1.0f);
        setParam(host.apvts, NEQ::params::linkChannels, 1.0f);
        setParam(host.apvts, "hmfGain", 6.0f);
        setParam(host.apvts, "hmfFreq", 2000.0f);

        constexpr int blockSize = 512;
        juce::dsp::ProcessSpec spec { 48000.0, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double phase = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 2000.0 / 48000.0;
        double pL = 0.0, pR = 0.0;

        for (int blk = 0; blk < 60; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = static_cast<float>(std::sin(phase));
                buf.setSample(0, i, s * 0.5f);  // -6 dB
                buf.setSample(1, i, s * 0.125f); // -18 dB (exact 12.04 dB difference)
                phase += inc;
            }
            dsp.process(buf, host.apvts);
            if (blk >= 40)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    pL += buf.getSample(0, i) * buf.getSample(0, i);
                    pR += buf.getSample(1, i) * buf.getSample(1, i);
                }
            }
        }
        const double diffDb = 10.0 * std::log10(pL / std::max(1.0e-12, pR));
        const bool ok = std::abs(diffDb - 12.0412) < 0.05;
        std::cout << "[Stereo Link Auto-Gain] L-R Delta=" << diffDb << " dB (expected 12.04 dB) -> "
                  << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 6. CPU Benchmark (10 seconds stereo @ 48 kHz)
    for (int pm : { 0, 1, 2 })
    {
        DummyAudioProcessor host;
        NEQ::Processor dsp;
        setParam(host.apvts, NEQ::params::eqModel, 4.0f);
        setParam(host.apvts, NEQ::params::phaseMode, static_cast<float>(pm));
        setParam(host.apvts, NEQ::params::oversampling, 1.0f);
        setParam(host.apvts, NEQ::params::drive, 35.0f);
        setParam(host.apvts, "lfGain", 2.0f);
        setParam(host.apvts, "lmfDynRange", -3.0f);
        setParam(host.apvts, "hmfDynRange", -3.0f);
        setParam(host.apvts, "hfGain", 2.0f);

        constexpr int blockSize = 512;
        juce::dsp::ProcessSpec spec { 48000.0, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        for (int i = 0; i < blockSize; ++i)
        {
            buf.setSample(0, i, 0.25f * std::sin(0.05f * static_cast<float>(i)));
            buf.setSample(1, i, 0.25f * std::cos(0.05f * static_cast<float>(i)));
        }

        const int blocks = static_cast<int>((48000.0 * 10.0) / blockSize);
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            dsp.process(buf, host.apvts);
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double cpuPct = (elapsedSec / 10.0) * 100.0;
        const bool ok = cpuPct < 15.0;
        std::cout << "[CPU " << NEQ::params::kPhaseModeNames[static_cast<size_t>(pm)]
                  << "] 10s stereo in " << elapsedSec * 1000.0 << " ms (" << cpuPct << "% RT) -> "
                  << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 7. Dynamic EQ OS Rate Invariance (1x vs 4x should match closely)
    {
        auto measureDynAtOs = [](int osIdx)
        {
            DummyAudioProcessor host;
            NEQ::Processor dsp;
            setParam(host.apvts, NEQ::params::phaseMode, 0.0f);
            setParam(host.apvts, NEQ::params::oversampling, static_cast<float>(osIdx));
            setParam(host.apvts, "hmfFreq", 2000.0f);
            setParam(host.apvts, "hmfQ", 1.5f);
            setParam(host.apvts, "hmfDynThresh", -18.0f);
            setParam(host.apvts, "hmfDynRange", -6.0f);
            return measureSineGainDb(dsp, host.apvts, 48000.0, 2000.0, 0.50);
        };
        const double g1x = measureDynAtOs(0);
        const double g4x = measureDynAtOs(2);
        const bool ok = (g1x < -3.0) && (g4x < -3.0) && (std::abs(g1x - g4x) < 0.35);
        std::cout << "[DynEQ OS Invariance] 1x=" << g1x << " dB, 4x=" << g4x << " dB -> "
                  << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 8. External Sidechain Keying Verification
    {
        DummyAudioProcessor host;
        NEQ::Processor dsp;
        setParam(host.apvts, NEQ::params::phaseMode, 0.0f);
        setParam(host.apvts, NEQ::params::oversampling, 0.0f);
        setParam(host.apvts, NEQ::params::extSc, 1.0f);
        setParam(host.apvts, "lfFreq", 80.0f);
        setParam(host.apvts, "lfBell", 1.0f);
        setParam(host.apvts, "lfDynThresh", -20.0f);
        setParam(host.apvts, "lfDynRange", -8.0f);

        constexpr int blockSize = 512;
        constexpr double sr = 48000.0;
        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> mainBuf(2, blockSize);
        juce::AudioBuffer<float> scBuf(2, blockSize);
        double phase = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 80.0 / sr;

        auto runKeyed = [&](float scAmp)
        {
            dsp.reset();
            phase = 0.0;
            double inP = 0.0, outP = 0.0;
            bool finite = true;
            for (int blk = 0; blk < 50; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float s = static_cast<float>(std::sin(phase));
                    const float mainS = s * 0.02f; // -34 dBFS quiet main
                    const float scS   = s * scAmp;
                    mainBuf.setSample(0, i, mainS);
                    mainBuf.setSample(1, i, mainS);
                    scBuf.setSample(0, i, scS);
                    scBuf.setSample(1, i, scS);
                    phase += inc;
                    if (blk >= 30) inP += static_cast<double>(mainS) * static_cast<double>(mainS);
                }
                dsp.process(mainBuf, host.apvts, &scBuf);
                for (int i = 0; i < blockSize; ++i)
                {
                    const float y = mainBuf.getSample(0, i);
                    if (!std::isfinite(y)) finite = false;
                    if (blk >= 30) outP += static_cast<double>(y) * static_cast<double>(y);
                }
            }
            return finite ? 10.0 * std::log10(std::max(1.0e-18, outP / std::max(1.0e-18, inP))) : 999.0;
        };

        const double silentScGain = runKeyed(0.0f);
        const double loudScGain   = runKeyed(0.6f);
        const bool ok = (std::abs(silentScGain) < 0.35) && (loudScGain < -3.5);
        std::cout << "[External Sidechain] SilentSC=" << silentScGain << " dB, LoudSC=" << loudScGain
                  << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 9. Linear-Phase Resolutions (LOW / MED / HIGH) + Latency check
    {
        bool allOk = true;
        const std::array<int, 3> expectedLat { 1536, 3072, 6144 };
        for (int res = 0; res < NEQ::params::kLinPhaseResCount; ++res)
        {
            DummyAudioProcessor host;
            NEQ::Processor dsp;
            setParam(host.apvts, NEQ::params::phaseMode, static_cast<float>(NEQ::params::phaseLinear));
            setParam(host.apvts, NEQ::params::linPhaseRes, static_cast<float>(res));
            setParam(host.apvts, "lfFreq", 80.0f);
            setParam(host.apvts, "lfGain", 6.0f);

            const double g30 = measureSineGainDb(dsp, host.apvts, 44100.0, 30.0);
            const int lat = dsp.getLatencySamples();
            const bool ok = (g30 > 4.5 && g30 < 6.8) && (lat == expectedLat[static_cast<size_t>(res)]);
            if (!ok) allOk = false;
            std::cout << "[LIN Res " << NEQ::params::kLinPhaseResNames[static_cast<size_t>(res)]
                      << "] LF@30Hz=" << g30 << " dB, Latency=" << lat << " samp -> "
                      << (ok ? "PASS" : "FAIL") << "\n";
        }
        if (!allOk) ++failures;
    }

    // 10. Per-Band ST / M / S Placement & LF/HF Q
    {
        DummyAudioProcessor host;
        NEQ::Processor dsp;
        setParam(host.apvts, NEQ::params::phaseMode, 0.0f);
        setParam(host.apvts, NEQ::params::oversampling, 0.0f);
        setParam(host.apvts, "lmfFreq", 1000.0f);
        setParam(host.apvts, "lmfGain", 6.0f);
        setParam(host.apvts, "lmfPlace", static_cast<float>(NEQ::params::placeMid)); // Mid only

        constexpr int blockSize = 512;
        constexpr double sr = 48000.0;
        juce::dsp::ProcessSpec spec { sr, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double phase = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;

        auto measureMsSplit = [&](bool outOfPhase)
        {
            dsp.reset();
            phase = 0.0;
            double inP = 0.0, outP = 0.0;
            for (int blk = 0; blk < 40; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float s = static_cast<float>(0.25 * std::sin(phase));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, outOfPhase ? -s : s);
                    phase += inc;
                    if (blk >= 20) inP += static_cast<double>(s) * static_cast<double>(s);
                }
                dsp.process(buf, host.apvts);
                if (blk >= 20)
                {
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const double y = static_cast<double>(buf.getSample(0, i));
                        outP += y * y;
                    }
                }
            }
            return 10.0 * std::log10(std::max(1.0e-18, outP / std::max(1.0e-18, inP)));
        };

        const double midSignalGain  = measureMsSplit(false); // Pure Mid -> should get +6 dB
        const double sideSignalGain = measureMsSplit(true);  // Pure Side -> should stay ~0 dB
        const bool ok = (std::abs(midSignalGain - 6.0) < 0.35) && (std::abs(sideSignalGain) < 0.25);
        std::cout << "[Per-Band M Placement] MidGain=" << midSignalGain << " dB, SideGain=" << sideSignalGain
                  << " dB -> " << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 11. Async Real-Time Linear-Phase HIGH Non-Blocking Kernel Sweep Test
    {
        DummyAudioProcessor host;
        NEQ::Processor dsp;
        setParam(host.apvts, NEQ::params::phaseMode, static_cast<float>(NEQ::params::phaseLinear));
        setParam(host.apvts, NEQ::params::linPhaseRes, static_cast<float>(NEQ::params::linResHigh));
        setParam(host.apvts, "lmfGain", 6.0f);
        setParam(host.apvts, "lmfFreq", 500.0f);

        constexpr int blockSize = 256;
        juce::dsp::ProcessSpec spec { 48000.0, blockSize, 2 };
        dsp.prepare(spec);
        juce::AudioBuffer<float> buf(2, blockSize);
        double maxBlockMs = 0.0;
        bool allFinite = true;

        for (int blk = 0; blk < 120; ++blk)
        {
            // Continuously tweak frequency every block to stress background worker
            setParam(host.apvts, "lmfFreq", 400.0f + static_cast<float>(blk) * 8.0f);
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.25f * std::sin(0.08f * static_cast<float>(blk * blockSize + i));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            const auto t0 = std::chrono::steady_clock::now();
            dsp.process(buf, host.apvts, nullptr, false); // real-time async mode!
            const auto t1 = std::chrono::steady_clock::now();
            const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            if (ms > maxBlockMs) maxBlockMs = ms;
            for (int i = 0; i < blockSize; ++i)
                if (!std::isfinite(buf.getSample(0, i)) || !std::isfinite(buf.getSample(1, i)))
                    allFinite = false;
        }
        const bool ok = allFinite && (maxBlockMs < 3.0);
        std::cout << "[Async LIN HIGH Sweep] MaxBlock=" << maxBlockMs << " ms, Finite="
                  << (allFinite ? "YES" : "NO") << " -> " << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 12. Spectrum EQ Match & Linear-Phase External Sidechain Alignment
    {
        DummyAudioProcessor host;
        NEQ::Processor dsp;
        constexpr double sr = 48000.0;
        constexpr int N = 4096;
        std::vector<float> refSig(N, 0.0f), srcSig(N, 0.0f);
        for (int i = 0; i < N; ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const double lo = std::sin(2.0 * juce::MathConstants<double>::pi * 90.0 * t);
            const double hi = std::sin(2.0 * juce::MathConstants<double>::pi * 7500.0 * t);
            srcSig[static_cast<size_t>(i)] = static_cast<float>(0.5 * lo + 0.1 * hi); // Bass heavy, dull highs
            refSig[static_cast<size_t>(i)] = static_cast<float>(0.1 * lo + 0.5 * hi); // Bright target
        }
        dsp.captureMatchReference(refSig.data(), N, sr);
        dsp.captureMatchSource(srcSig.data(), N, sr);
        const bool matchSolved = dsp.solveEqMatch(host.apvts, 100.0f);
        const float lfG = host.apvts.getRawParameterValue("lfGain")->load();
        const float hfG = host.apvts.getRawParameterValue("hfGain")->load();

        // Linear-Phase + External Sidechain Dynamic EQ timing test
        DummyAudioProcessor scHost;
        NEQ::Processor scDsp;
        setParam(scHost.apvts, NEQ::params::phaseMode, static_cast<float>(NEQ::params::phaseLinear));
        setParam(scHost.apvts, NEQ::params::linPhaseRes, static_cast<float>(NEQ::params::linResLow)); // 1536 smp lat
        setParam(scHost.apvts, NEQ::params::extSc, 1.0f);
        setParam(scHost.apvts, "lmfFreq", 1000.0f);
        setParam(scHost.apvts, "lmfDynThresh", -30.0f);
        setParam(scHost.apvts, "lmfDynRange", -10.0f);
        scDsp.setDynSpeedScale(0.5f);
        scDsp.prepare({ sr, 512, 2 });
        juce::AudioBuffer<float> mainB(2, 512), scB(2, 512);
        double ph = 0.0;
        const double inc = 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;
        for (int blk = 0; blk < 20; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = static_cast<float>(0.4 * std::sin(ph));
                mainB.setSample(0, i, s); mainB.setSample(1, i, s);
                scB.setSample(0, i, s);   scB.setSample(1, i, s);
                ph += inc;
            }
            scDsp.process(mainB, scHost.apvts, &scB, true);
        }
        const float dynCut = scDsp.getMeterSnapshot().dynGainDb[0][1];
        const bool ok = matchSolved && (lfG < -3.0f) && (hfG > 3.0f) && (dynCut < -3.0f);
        std::cout << "[EQ Match & LIN Ext-SC DynEQ] Match(LF=" << lfG << "dB, HF=" << hfG
                  << "dB), LinPhaseExtSC=" << dynCut << "dB -> " << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    // 13. Pro-Q 4 Breakthrough: Spectral Dynamics, 20-Band Extra Bank & Cross-Instance Collision Hub
    {
        constexpr double sr = 48000.0;
        // 13a: Spectral Dynamics selectively tames harsh 3 kHz resonance while preserving 500 Hz broadband
        auto measureSpecTone = [&](float depthDb, double probeHz) -> double
        {
            DummyAudioProcessor host;
            NEQ::Processor dsp;
            setParam(host.apvts, NEQ::params::oversampling, 0.0f);
            setParam(host.apvts, NEQ::params::spectralDynDepth, depthDb);
            setParam(host.apvts, NEQ::params::spectralDynThresh, -30.0f);
            setParam(host.apvts, NEQ::params::spectralDynLowHz, 200.0f);
            setParam(host.apvts, NEQ::params::spectralDynHighHz, 10000.0f);
            dsp.prepare({ sr, 512, 2 });

            juce::AudioBuffer<float> buf(2, 512);
            uint32_t rng = 0x12345678u;
            double ph = 0.0;
            double corrCos = 0.0, corrSin = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 30; ++blk)
            {
                for (int i = 0; i < 512; ++i)
                {
                    rng = rng * 1664525u + 1013904223u;
                    const float noise = (static_cast<float>(rng >> 16) / 32768.0f - 1.0f) * 0.08f;
                    const float res = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 3000.0 * ph / sr));
                    const float s = noise + res;
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                    ph += 1.0;
                }
                dsp.process(buf, host.apvts);
                if (blk >= 16)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const double t = static_cast<double>(cnt) / sr;
                        const double y = static_cast<double>(buf.getSample(0, i));
                        corrCos += y * std::cos(2.0 * juce::MathConstants<double>::pi * probeHz * t);
                        corrSin += y * std::sin(2.0 * juce::MathConstants<double>::pi * probeHz * t);
                        ++cnt;
                    }
                }
            }
            const double amp = 2.0 * std::hypot(corrCos, corrSin) / std::max(1, cnt);
            return 20.0 * std::log10(std::max(1.0e-7, amp));
        };

        const double resOff = measureSpecTone(0.0f, 3000.0);
        const double resOn  = measureSpecTone(12.0f, 3000.0);
        const double specCutDb = resOn - resOff;

        // 13b: 20-Band Precision Bank (extra band #12 = -12 dB Bell @ 1.5 kHz)
        DummyAudioProcessor ebHost;
        NEQ::Processor ebDsp;
        setParam(ebHost.apvts, NEQ::params::oversampling, 0.0f);
        ebDsp.prepare({ sr, 512, 2 });
        NEQ::ExtraBandSpec ebSpec;
        ebSpec.enabled = true;
        ebSpec.type = NEQ::ExtraBandType::Bell;
        ebSpec.freqHz = 1500.0f;
        ebSpec.gainDb = -12.0f;
        ebSpec.q = 2.0f;
        ebDsp.setExtraBand(12, ebSpec);
        juce::AudioBuffer<float> ebBuf(2, 512);
        double ebPh = 0.0, ebOutSq = 0.0, ebInSq = 0.0;
        for (int blk = 0; blk < 12; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = static_cast<float>(0.4 * std::sin(2.0 * juce::MathConstants<double>::pi * 1500.0 * (ebPh++) / sr));
                ebBuf.setSample(0, i, s); ebBuf.setSample(1, i, s);
                if (blk >= 6) ebInSq += s * s;
            }
            ebDsp.process(ebBuf, ebHost.apvts);
            if (blk >= 6)
                for (int i = 0; i < 512; ++i) ebOutSq += ebBuf.getSample(0, i) * ebBuf.getSample(0, i);
        }
        const double ebGainDb = 10.0 * std::log10(std::max(1e-12, ebOutSq) / std::max(1e-12, ebInSq));

        // 13c: Cross-Instance Collision Hub (2 instances sharing 1 kHz energy)
        DummyAudioProcessor hA, hB;
        NEQ::Processor pA, pB;
        pA.setInstanceName("Lead Vocal");
        pB.setInstanceName("Rhythm Guitar");
        pA.prepare({ sr, 512, 2 });
        pB.prepare({ sr, 512, 2 });
        juce::AudioBuffer<float> bA(2, 512), bB(2, 512);
        double p1 = 0.0;
        for (int blk = 0; blk < 8; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 1000.0 * (p1++) / sr));
                bA.setSample(0, i, s); bA.setSample(1, i, s);
                bB.setSample(0, i, s); bB.setSample(1, i, s);
            }
            pA.process(bA, hA.apvts);
            pB.process(bB, hB.apvts);
        }
        pA.publishInstanceSpectrumNow();
        pB.publishInstanceSpectrumNow();
        std::array<float, NEQ::kHubSpecBands> coll {};
        pA.computeCollisions(coll, pB.getInstanceSlotId());
        float maxColl = 0.0f;
        for (float c : coll) maxColl = std::max(maxColl, c);
        const auto instList = pA.getActiveInstances();

        const bool ok = (specCutDb < -4.0) && (std::abs(ebGainDb - (-12.0)) < 0.8)
                     && (instList.size() >= 2) && (maxColl > 0.5f);
        std::cout << "[Pro-Q 4: SpectralDyn + 20-Band + Hub] SpecCut3k=" << specCutDb
                  << "dB, ExtraBand12=" << ebGainDb << "dB, HubInst=" << instList.size()
                  << ", MaxColl=" << maxColl << " -> " << (ok ? "PASS" : "FAIL") << "\n";
        if (!ok) ++failures;
    }

    std::cout << "\nTotal failures: " << failures << "\n";
    return failures == 0 ? 0 : 1;
}

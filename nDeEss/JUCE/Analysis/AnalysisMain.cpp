#include <cmath>
#include <iomanip>
#include <iostream>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NDeEssProcessor.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
void setParam(juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

double rmsDb(const juce::AudioBuffer<float>& buf, int ch = 0)
{
    const float* d = buf.getReadPointer(ch);
    double sum = 0.0;
    for (int i = 0; i < buf.getNumSamples(); ++i)
        sum += static_cast<double>(d[i]) * static_cast<double>(d[i]);
    return 20.0 * std::log10(std::max(1.0e-9, std::sqrt(sum / std::max(1, buf.getNumSamples()))));
}

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NDeEssAudioProcessor proc;
    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    proc.prepareToPlay(sr, blockSize);

    // Showcase preset: Resonance Tamer 16-Band (shows Pre/Post FFT + 16-band dynamic attenuation curve)
    proc.setCurrentProgram(6); // "Resonance Tamer 16-Band"
    setParam(proc.getState(), NDeEss::params::freq, 5200.0f);
    setParam(proc.getState(), NDeEss::params::width, 1.15f);
    setParam(proc.getState(), NDeEss::params::threshold, -23.0f);
    setParam(proc.getState(), NDeEss::params::range, 14.0f);
    setParam(proc.getState(), NDeEss::params::sharpness, 72.0f);

    // Feed ~2.4 seconds of realistic vocal-like harmonic spectrum + sibilant/resonant bursts
    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;
    const int totalBlocks = static_cast<int>((2.4 * sr) / blockSize);
    int64_t sampleIdx = 0;
    uint32_t rng = 0x13579bdfu;

    auto nextWhite = [&rng]() -> double
    {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<double>(rng & 0x00ffffffu) / static_cast<double>(0x00800000u)) - 1.0;
    };

    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const double t = static_cast<double>(sampleIdx) / sr;
            const double twoPi = juce::MathConstants<double>::twoPi;

            // Rich vocal body harmonics (210 Hz fundamental + formants)
            const double body = 0.14 * std::sin(twoPi * 210.0 * t)
                              + 0.10 * std::sin(twoPi * 420.0 * t)
                              + 0.08 * std::sin(twoPi * 630.0 * t)
                              + 0.05 * std::sin(twoPi * 1050.0 * t)
                              + 0.04 * std::sin(twoPi * 1680.0 * t);

            // Harsh resonant spikes + bright sibilant bursts across 3.2 kHz .. 9.5 kHz
            const double sibEnv = 0.78 + 0.22 * std::sin(twoPi * 2.5 * t);
            const double harsh = sibEnv * (0.14 * std::sin(twoPi * 3550.0 * t)
                                         + 0.22 * std::sin(twoPi * 5200.0 * t)
                                         + 0.18 * std::sin(twoPi * 7250.0 * t)
                                         + 0.10 * std::sin(twoPi * 9600.0 * t)
                                         + 0.04 * nextWhite());

            const double sL = body + harsh;
            const double sR = body * 0.96 + harsh * 0.94 + 0.03 * std::sin(twoPi * 5220.0 * t);
            buf.setSample(0, i, static_cast<float>(sL));
            buf.setSample(1, i, static_cast<float>(sR));
            ++sampleIdx;
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NDeEssAudioProcessorEditor*>(editor.get()))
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

    std::cout << "=== nDeEss Offline DSP Verification Suite ===\n\n";

    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    NDeEssAudioProcessor proc;
    auto& state = proc.getState();
    proc.prepareToPlay(sr, blockSize);
    juce::MidiBuffer midi;

    auto processTone = [&](double freqHz, double amp, int numBlocks) -> double
    {
        juce::AudioBuffer<float> buf(2, blockSize);
        double lastDb = -120.0;
        int64_t idx = 0;
        for (int b = 0; b < numBlocks; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = static_cast<float>(amp * std::sin(juce::MathConstants<double>::twoPi * freqHz * static_cast<double>(idx++) / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            lastDb = rmsDb(buf, 0);
        }
        return lastDb;
    };

    // 1. Vocal mode sibilance attenuation vs low-frequency preservation
    proc.setCurrentProgram(0);
    setParam(state, NDeEss::params::freq, 6500.0f);
    setParam(state, NDeEss::params::threshold, -24.0f);
    setParam(state, NDeEss::params::range, 12.0f);
    setParam(state, NDeEss::params::relative, 0.0f);

    const double lowOutDb = processTone(250.0, 0.25, 24);
    const double sibOutDb = processTone(6500.0, 0.25, 24);
    const double inRefDb  = 20.0 * std::log10(0.25 / std::sqrt(2.0));
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "[Vocal Mode] Input Ref: " << inRefDb << " dBFS | 250 Hz Out: " << lowOutDb
              << " dBFS | 6.5 kHz Out: " << sibOutDb << " dBFS (Atten: " << (inRefDb - sibOutDb) << " dB)\n";

    // 2. Resonance 16-Band mode
    proc.setCurrentProgram(6);
    setParam(state, NDeEss::params::relative, 0.0f);
    const double resOutDb = processTone(4200.0, 0.25, 24);
    std::cout << "[Resonance 16-Band] 4.2 kHz Out: " << resOutDb
              << " dBFS (Atten: " << (inRefDb - resOutDb) << " dB)\n";

    // 3. Relative/Auto threshold invariance
    proc.setCurrentProgram(0);
    setParam(state, NDeEss::params::relative, 1.0f);
    setParam(state, NDeEss::params::threshold, -22.0f);
    const double quietOut = processTone(6500.0, 0.05, 24);
    const double quietRef = 20.0 * std::log10(0.05 / std::sqrt(2.0));
    const double loudOut  = processTone(6500.0, 0.40, 24);
    const double loudRef  = 20.0 * std::log10(0.40 / std::sqrt(2.0));
    std::cout << "[Relative Auto] Quiet GR: " << (quietRef - quietOut)
              << " dB | Loud GR: " << (loudRef - loudOut) << " dB\n";

    // 4. Latency check (constant on bypass)
    setParam(state, NDeEss::params::lookahead, 2.0f);
    setParam(state, NDeEss::params::bypass, 0.0f);
    processTone(1000.0, 0.1, 4);
    const int activeLat = proc.getDsp().getLatencySamples();
    setParam(state, NDeEss::params::bypass, 1.0f);
    processTone(1000.0, 0.1, 4);
    const int bypassLat = proc.getDsp().getLatencySamples();
    setParam(state, NDeEss::params::bypass, 0.0f);
    std::cout << "[Lookahead] 2.0 ms -> Active Latency: " << activeLat
              << " smp | Bypass Latency: " << bypassLat << " smp\n";

    // 5. Overlap-Normalized 16-Band Resonance Bank cap check
    proc.setCurrentProgram(6); // Resonance 16-Band
    setParam(state, NDeEss::params::freq, 5000.0f);
    setParam(state, NDeEss::params::width, 1.5f);
    setParam(state, NDeEss::params::threshold, -36.0f);
    setParam(state, NDeEss::params::range, 8.0f);
    setParam(state, NDeEss::params::relative, 0.0f);
    {
        juce::AudioBuffer<float> buf(2, blockSize);
        double inSum = 0.0, outSum = 0.0;
        int64_t idx = 0;
        const std::array<double, 5> freqs { 3600.0, 4300.0, 5000.0, 5800.0, 6700.0 };
        for (int b = 0; b < 32; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                double s = 0.0;
                const double t = static_cast<double>(idx++) / sr;
                for (double f : freqs)
                    s += 0.08 * std::sin(juce::MathConstants<double>::twoPi * f * t);
                buf.setSample(0, i, static_cast<float>(s));
                buf.setSample(1, i, static_cast<float>(s));
                if (b >= 24) inSum += s * s;
            }
            proc.processBlock(buf, midi);
            if (b >= 24)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double y = buf.getSample(0, i);
                    outSum += y * y;
                }
            }
        }
        const double totalAttenDb = 10.0 * std::log10(std::max(1.0e-12, inSum) / std::max(1.0e-12, outSum));
        std::cout << "[Resonance Overlap-Norm] 5-Tone Cluster Atten: " << totalAttenDb
                  << " dB (Max Range: 8.00 dB)\n";
    }

    // 6. Mid/Side Channel Mode (MID tames center vocal, preserves wide side)
    proc.setCurrentProgram(12); // Master Bus Air Polish
    setParam(state, NDeEss::params::channelMode, static_cast<float>(NDeEss::params::kChMid));
    setParam(state, NDeEss::params::freq, 6500.0f);
    setParam(state, NDeEss::params::threshold, -28.0f);
    setParam(state, NDeEss::params::range, 10.0f);
    setParam(state, NDeEss::params::relative, 0.0f);
    {
        juce::AudioBuffer<float> buf(2, blockSize);
        double midInSq = 0.0, midOutSq = 0.0, sideInSq = 0.0, sideOutSq = 0.0;
        int64_t idx = 0;
        for (int b = 0; b < 28; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const double t = static_cast<double>(idx++) / sr;
                const double mSig = 0.25 * std::sin(juce::MathConstants<double>::twoPi * 6500.0 * t);
                const double sSig = 0.20 * std::sin(juce::MathConstants<double>::twoPi * 8200.0 * t);
                buf.setSample(0, i, static_cast<float>(mSig + sSig));
                buf.setSample(1, i, static_cast<float>(mSig - sSig));
                if (b >= 20) { midInSq += mSig * mSig; sideInSq += sSig * sSig; }
            }
            proc.processBlock(buf, midi);
            if (b >= 20)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double yL = buf.getSample(0, i);
                    const double yR = buf.getSample(1, i);
                    const double mOut = 0.5 * (yL + yR);
                    const double sOut = 0.5 * (yL - yR);
                    midOutSq += mOut * mOut;
                    sideOutSq += sOut * sOut;
                }
            }
        }
        const double midAtten  = 10.0 * std::log10(std::max(1.0e-12, midInSq) / std::max(1.0e-12, midOutSq));
        const double sideAtten = 10.0 * std::log10(std::max(1.0e-12, sideInSq) / std::max(1.0e-12, sideOutSq));
        std::cout << "[M/S MID Mode] Center Atten: " << midAtten << " dB | Side Atten: " << sideAtten << " dB\n";
    }

    // 7. Voiced / Sibilance Discriminator in VOCAL Relative mode
    proc.setCurrentProgram(0); // Vocal
    setParam(state, NDeEss::params::channelMode, static_cast<float>(NDeEss::params::kChStereo));
    setParam(state, NDeEss::params::freq, 6500.0f);
    setParam(state, NDeEss::params::threshold, -20.0f);
    setParam(state, NDeEss::params::range, 12.0f);
    setParam(state, NDeEss::params::relative, 1.0f);
    {
        // Bright sung vowel (strong 250/500/900 Hz formants + moderate 6.5 kHz upper harmonic)
        juce::AudioBuffer<float> buf(2, blockSize);
        int64_t idx = 0;
        float vowelGr = 0.0f;
        for (int b = 0; b < 24; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const double t = static_cast<double>(idx++) / sr;
                const double s = 0.22 * std::sin(juce::MathConstants<double>::twoPi * 260.0 * t)
                               + 0.16 * std::sin(juce::MathConstants<double>::twoPi * 520.0 * t)
                               + 0.12 * std::sin(juce::MathConstants<double>::twoPi * 900.0 * t)
                               + 0.08 * std::sin(juce::MathConstants<double>::twoPi * 6500.0 * t);
                buf.setSample(0, i, static_cast<float>(s));
                buf.setSample(1, i, static_cast<float>(s));
            }
            proc.processBlock(buf, midi);
            vowelGr = proc.getDsp().getMeters().currentGrDb;
        }
        // Unvoiced sibilant (6.5 kHz focus, no low-mid formants)
        processTone(6500.0, 0.20, 24);
        const float sibGr = proc.getDsp().getMeters().currentGrDb;
        std::cout << "[Vocal Voiced Guard] Sung Vowel GR: " << vowelGr
                  << " dB | Unvoiced Sibilant GR: " << sibGr << " dB\n";
    }

    // 8. SC Listen check & NaN/Inf sweep
    setParam(state, NDeEss::params::scListen, 1.0f);
    const double scLowDb  = processTone(200.0, 0.25, 12);
    const double scBandDb = processTone(6500.0, 0.25, 12);
    setParam(state, NDeEss::params::scListen, 0.0f);
    std::cout << "[SC Listen] 200 Hz: " << scLowDb << " dBFS | 6.5 kHz: " << scBandDb << " dBFS\n";

    // 9. SPECTRAL Mode (1024-pt 75% OLA): Surgical 5.2 kHz attenuation vs 3.5 kHz & 7.5 kHz preservation
    {
        auto measureToneMagDb = [&](const std::vector<double>& sig, double targetHz) -> double
        {
            double re = 0.0, im = 0.0;
            const size_t n = sig.size();
            for (size_t i = 0; i < n; ++i)
            {
                const double ph = juce::MathConstants<double>::twoPi * targetHz * static_cast<double>(i) / sr;
                const double w  = 0.5 * (1.0 - std::cos(juce::MathConstants<double>::twoPi * static_cast<double>(i) / static_cast<double>(n)));
                re += sig[i] * w * std::cos(ph);
                im -= sig[i] * w * std::sin(ph);
            }
            const double mag = (4.0 / static_cast<double>(n)) * std::hypot(re, im);
            return 20.0 * std::log10(std::max(1.0e-9, mag));
        };

        proc.setCurrentProgram(0);
        setParam(state, NDeEss::params::mode, static_cast<float>(NDeEss::params::kSpectral));
        setParam(state, NDeEss::params::channelMode, static_cast<float>(NDeEss::params::kChStereo));
        setParam(state, NDeEss::params::freq, 5200.0f);
        setParam(state, NDeEss::params::width, 1.4f);
        setParam(state, NDeEss::params::threshold, -11.0f);
        setParam(state, NDeEss::params::range, 16.0f);
        setParam(state, NDeEss::params::sharpness, 85.0f);
        setParam(state, NDeEss::params::attack, 1.5f);
        setParam(state, NDeEss::params::release, 60.0f);
        setParam(state, NDeEss::params::relative, 0.0f);
        setParam(state, NDeEss::params::sensLow, 0.0f);
        setParam(state, NDeEss::params::sensMid, 0.0f);
        setParam(state, NDeEss::params::sensHigh, 0.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        std::vector<double> inCap, outCap;
        inCap.reserve(8192);
        outCap.reserve(8192);
        int64_t idx = 0;
        for (int b = 0; b < 48; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const double t = static_cast<double>(idx++) / sr;
                const double twoPi = juce::MathConstants<double>::twoPi;
                const double s = 0.09 * std::sin(twoPi * 3500.0 * t)
                               + 0.35 * std::sin(twoPi * 5200.0 * t)
                               + 0.09 * std::sin(twoPi * 7500.0 * t);
                buf.setSample(0, i, static_cast<float>(s));
                buf.setSample(1, i, static_cast<float>(s));
                if (b >= 32) inCap.push_back(s);
            }
            proc.processBlock(buf, midi);
            if (b >= 32)
            {
                for (int i = 0; i < blockSize; ++i)
                    outCap.push_back(static_cast<double>(buf.getSample(0, i)));
            }
        }

        const double atten3500 = measureToneMagDb(inCap, 3500.0) - measureToneMagDb(outCap, 3500.0);
        const double atten5200 = measureToneMagDb(inCap, 5200.0) - measureToneMagDb(outCap, 5200.0);
        const double atten7500 = measureToneMagDb(inCap, 7500.0) - measureToneMagDb(outCap, 7500.0);
        std::cout << "[SPECTRAL Surgical] 3.5 kHz Atten: " << atten3500
                  << " dB | 5.2 kHz Peak Atten: " << atten5200
                  << " dB | 7.5 kHz Atten: " << atten7500 << " dB\n";

        // Verify unity reconstruction when range = 0 dB
        setParam(state, NDeEss::params::range, 0.0f);
        const double unityOutDb = processTone(1000.0, 0.25, 24);
        std::cout << "[SPECTRAL Unity COLA] 1 kHz Ref: " << inRefDb
                  << " dBFS | Out: " << unityOutDb
                  << " dBFS (Err: " << std::abs(unityOutDb - inRefDb) << " dB)\n";
    }

    // 10. SPECTRAL Mode PDC Latency Reporting (1024 smp active & bypass, reverts on VOCAL)
    {
        setParam(state, NDeEss::params::mode, static_cast<float>(NDeEss::params::kSpectral));
        setParam(state, NDeEss::params::bypass, 0.0f);
        processTone(1000.0, 0.1, 4);
        const int specActiveLat = proc.getDsp().getLatencySamples();

        setParam(state, NDeEss::params::bypass, 1.0f);
        processTone(1000.0, 0.1, 4);
        const int specBypassLat = proc.getDsp().getLatencySamples();

        setParam(state, NDeEss::params::bypass, 0.0f);
        setParam(state, NDeEss::params::mode, static_cast<float>(NDeEss::params::kVocal));
        setParam(state, NDeEss::params::lookahead, 1.5f);
        processTone(1000.0, 0.1, 4);
        const int vocalLat = proc.getDsp().getLatencySamples();

        std::cout << "[SPECTRAL PDC] Active: " << specActiveLat
                  << " smp | Bypass: " << specBypassLat
                  << " smp | Reverted VOCAL (1.5ms): " << vocalLat << " smp\n";
    }

    // 11. 3-Node Sensitivity Weighting Curve check in SPECTRAL & RESONANCE modes
    {
        setParam(state, NDeEss::params::mode, static_cast<float>(NDeEss::params::kSpectral));
        setParam(state, NDeEss::params::freq, 5000.0f);
        setParam(state, NDeEss::params::width, 1.2f);
        setParam(state, NDeEss::params::threshold, -18.0f);
        setParam(state, NDeEss::params::range, 16.0f);
        setParam(state, NDeEss::params::sharpness, 60.0f);
        setParam(state, NDeEss::params::relative, 0.0f);
        setParam(state, NDeEss::params::sensLow, 0.0f);
        setParam(state, NDeEss::params::sensHigh, 0.0f);

        setParam(state, NDeEss::params::sensMid, -12.0f);
        const double outNeg = processTone(5000.0, 0.14, 24);
        setParam(state, NDeEss::params::sensMid, 0.0f);
        const double outZero = processTone(5000.0, 0.14, 24);
        setParam(state, NDeEss::params::sensMid, 12.0f);
        const double outPos = processTone(5000.0, 0.14, 24);
        const double ref5k = 20.0 * std::log10(0.14 / std::sqrt(2.0));

        std::cout << "[3-Node Sensitivity @ 5 kHz] -12 dB GR: " << (ref5k - outNeg)
                  << " dB | 0 dB GR: " << (ref5k - outZero)
                  << " dB | +12 dB GR: " << (ref5k - outPos) << " dB\n";
    }

    // 12. SPLIT Mode Phase-Coherent Mix=50% & DELTA Null at Crossover (Zero Comb-Filter Notch)
    {
        setParam(state, NDeEss::params::mode, static_cast<float>(NDeEss::params::kSplit));
        setParam(state, NDeEss::params::channelMode, static_cast<float>(NDeEss::params::kChStereo));
        setParam(state, NDeEss::params::freq, 5000.0f);
        setParam(state, NDeEss::params::range, 0.0f); // 0 dB GR -> pure crossover
        setParam(state, NDeEss::params::mix, 50.0f);
        setParam(state, NDeEss::params::delta, 0.0f);
        const double mix50Out = processTone(5000.0, 0.25, 24);
        const double mix50Err = std::abs(mix50Out - inRefDb);

        setParam(state, NDeEss::params::mix, 100.0f);
        setParam(state, NDeEss::params::delta, 1.0f);
        const double splitDeltaDb = processTone(5000.0, 0.25, 24);
        setParam(state, NDeEss::params::delta, 0.0f);

        std::cout << "[SPLIT Comb-Notch Fix @ 5 kHz] Mix50 Err: " << mix50Err
                  << " dB | DELTA Null: " << (splitDeltaDb - inRefDb) << " dB\n";
    }

    std::cout << "\nAll nDeEss DSP checks complete.\n";
    return 0;
}

#include <cmath>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "NTuneProcessor.h"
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
    {
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            if (!std::isfinite(buf.getSample(ch, i)))
                return false;
        }
    }
    return true;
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

int renderScreenshot(const juce::String& outPath)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    NTuneAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(1); // "Transparent Vocal Polish"

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double phase = 0.0;

    // Feed a realistic vocal-like melody with vibrato & slight pitch drift
    constexpr int totalBlocks = 190;
    for (int blk = 0; blk < totalBlocks; ++blk)
    {
        const double tBlk = static_cast<double>(blk) / static_cast<double>(totalBlocks);
        double baseHz = 261.63; // C4
        if (tBlk > 0.25 && tBlk <= 0.50) baseHz = 298.0;  // slightly sharp D4
        else if (tBlk > 0.50 && tBlk <= 0.75) baseHz = 326.0; // slightly flat E4
        else if (tBlk > 0.75) baseHz = 396.0; // slightly sharp G4

        for (int i = 0; i < 512; ++i)
        {
            const double t = (static_cast<double>(blk * 512 + i)) / 48000.0;
            const double vibratoHz = 4.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 5.2 * t);
            const double instHz = baseHz + vibratoHz;
            phase += 2.0 * juce::MathConstants<double>::pi * instHz / 48000.0;

            const double s = 0.36 * std::sin(phase)
                           + 0.18 * std::sin(2.0 * phase)
                           + 0.10 * std::sin(3.0 * phase)
                           + 0.05 * std::sin(4.0 * phase);
            buf.setSample(0, i, static_cast<float>(s));
            buf.setSample(1, i, static_cast<float>(s * 0.96));
        }
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (auto* e = dynamic_cast<NTuneAudioProcessorEditor*>(editor.get()))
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

double estimateDominantFreq(const juce::AudioBuffer<float>& buf, double sr)
{
    // Simple zero-crossing + autocorrelation check on channel 0 for offline verification
    const int n = buf.getNumSamples();
    const float* x = buf.getReadPointer(0);
    const int minLag = static_cast<int>(sr / 1200.0);
    const int maxLag = std::min(n / 2, static_cast<int>(sr / 60.0));
    std::vector<double> corrs(static_cast<size_t>(maxLag + 1), -1.0);
    double bestCorr = -1.0;
    int bestLag = minLag;
    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        double num = 0.0, d1 = 0.0, d2 = 0.0;
        for (int i = 0; i < n - lag; ++i)
        {
            num += static_cast<double>(x[i]) * static_cast<double>(x[i + lag]);
            d1 += static_cast<double>(x[i]) * static_cast<double>(x[i]);
            d2 += static_cast<double>(x[i + lag]) * static_cast<double>(x[i + lag]);
        }
        const double corr = num / std::sqrt(std::max(1.0e-12, d1 * d2));
        corrs[static_cast<size_t>(lag)] = corr;
        if (corr > bestCorr)
        {
            bestCorr = corr;
            bestLag = lag;
        }
    }
    const double thresh = bestCorr * 0.96;
    for (int lag = minLag + 1; lag < maxLag; ++lag)
    {
        const double c = corrs[static_cast<size_t>(lag)];
        if (c >= thresh && c >= corrs[static_cast<size_t>(lag - 1)] && c >= corrs[static_cast<size_t>(lag + 1)])
        {
            bestLag = lag;
            break;
        }
    }
    return sr / static_cast<double>(bestLag);
}
} // namespace

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::string(argv[i]) == "--screenshot" && i + 1 < argc)
            return renderScreenshot(juce::String(argv[i + 1]));
    }

    constexpr double sr = 48000.0;
    constexpr int blockSize = 512;
    bool allPassed = true;

    std::cout << "=== nTune Offline DSP Verification ===\n";

    // Gate 1: Pitch detection accuracy on 220 Hz and 440 Hz sine waves
    {
        auto testSine = [&](double freqHz, double& outDetHz, float& outConf)
        {
            NTuneAudioProcessor proc;
            proc.prepareToPlay(sr, blockSize);
            setParam(proc.getState(), NTune::params::kPower, 1.0f);
            setParam(proc.getState(), NTune::params::kScale, 0.0f); // Chromatic

            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            double ph = 0.0;
            for (int blk = 0; blk < 30; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float s = 0.5f * static_cast<float>(std::sin(ph));
                    ph += 2.0 * juce::MathConstants<double>::pi * freqHz / sr;
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
            }
            const auto m = proc.getDsp().getMeterSnapshot();
            outDetHz = m.detectedHz;
            outConf = m.confidence;
            return checkFinite(buf);
        };

        double det220 = 0.0, det440 = 0.0;
        float conf220 = 0.0f, conf440 = 0.0f;
        const bool fin220 = testSine(220.0, det220, conf220);
        const bool fin440 = testSine(440.0, det440, conf440);
        const bool pass1 = fin220 && fin440
                        && std::abs(det220 - 220.0) < 2.0 && conf220 > 0.80f
                        && std::abs(det440 - 440.0) < 2.0 && conf440 > 0.80f;
        allPassed &= pass1;
        std::cout << "[Gate 1] Pitch Detection: " << (pass1 ? "PASS" : "FAIL")
                  << " | 220Hz->" << std::fixed << std::setprecision(2) << det220 << "Hz (conf=" << conf220 << ")"
                  << " | 440Hz->" << det440 << "Hz (conf=" << conf440 << ")\n";
    }

    // Gate 2: Scale quantization & pitch correction output
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);
        setParam(proc.getState(), NTune::params::kKey, 0.0f);        // C
        setParam(proc.getState(), NTune::params::kScale, 1.0f);      // Major
        setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);// Hard-tune
        setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
        setParam(proc.getState(), NTune::params::kVibrato, 0.0f);
        setParam(proc.getState(), NTune::params::kMix, 100.0f);

        // Feed sharp 453 Hz (between A4=440 and A#4=466.16); C Major must snap to A4 (440 Hz)
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::AudioBuffer<float> capture(2, blockSize * 8);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 453.0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            if (blk >= 32)
            {
                const int off = (blk - 32) * blockSize;
                capture.copyFrom(0, off, buf, 0, 0, blockSize);
                capture.copyFrom(1, off, buf, 1, 0, blockSize);
            }
        }
        const auto m = proc.getDsp().getMeterSnapshot();
        const double outFreq = estimateDominantFreq(capture, sr);
        const bool pass2 = checkFinite(capture)
                        && std::abs(m.targetHz - 440.0) < 2.0
                        && std::abs(outFreq - 440.0) < 8.0;
        allPassed &= pass2;
        std::cout << "[Gate 2] Scale Quantization: " << (pass2 ? "PASS" : "FAIL")
                  << " | in=453Hz -> target=" << m.targetHz << "Hz, outEst=" << outFreq << "Hz\n";
    }

    // Gate 3: Formant shift finite & active
    {
        auto renderHarmonic = [&](float formantSt, juce::AudioBuffer<float>& outCap)
        {
            NTuneAudioProcessor proc;
            proc.prepareToPlay(sr, blockSize);
            setParam(proc.getState(), NTune::params::kPower, 1.0f);
            setParam(proc.getState(), NTune::params::kScale, 0.0f);
            setParam(proc.getState(), NTune::params::kFormant, formantSt);
            setParam(proc.getState(), NTune::params::kMix, 100.0f);

            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            double ph = 0.0;
            for (int blk = 0; blk < 24; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double s = 0.35 * std::sin(ph) + 0.25 * std::sin(2.0 * ph) + 0.15 * std::sin(4.0 * ph);
                    ph += 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;
                    buf.setSample(0, i, static_cast<float>(s));
                    buf.setSample(1, i, static_cast<float>(s));
                }
                proc.processBlock(buf, midi);
                if (blk >= 20)
                {
                    const int off = (blk - 20) * blockSize;
                    outCap.copyFrom(0, off, buf, 0, 0, blockSize);
                    outCap.copyFrom(1, off, buf, 1, 0, blockSize);
                }
            }
        };

        juce::AudioBuffer<float> cap0(2, blockSize * 4);
        juce::AudioBuffer<float> capPlus6(2, blockSize * 4);
        renderHarmonic(0.0f, cap0);
        renderHarmonic(6.0f, capPlus6);

        double diffSq = 0.0;
        const int total = cap0.getNumSamples();
        for (int i = 0; i < total; ++i)
        {
            const double d = static_cast<double>(cap0.getSample(0, i)) - static_cast<double>(capPlus6.getSample(0, i));
            diffSq += d * d;
        }
        const double diffRms = std::sqrt(diffSq / static_cast<double>(total));
        const double rms6 = bufferRms(capPlus6);
        const bool pass3 = checkFinite(cap0) && checkFinite(capPlus6) && rms6 > 0.05 && diffRms > 0.05;
        allPassed &= pass3;
        std::cout << "[Gate 3] Formant Shift (+6 st): " << (pass3 ? "PASS" : "FAIL")
                  << " | rms=" << rms6 << ", diffRms=" << diffRms << "\n";
    }

    // Gate 4: CPU headroom < 25%
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);
        setParam(proc.getState(), NTune::params::kFormant, 3.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int i = 0; i < blockSize; ++i)
        {
            const float s = 0.4f * static_cast<float>(std::sin(ph));
            ph += 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }

        constexpr int numBlocks = 200; // ~2.13 s of audio
        const auto t0 = std::chrono::high_resolution_clock::now();
        for (int blk = 0; blk < numBlocks; ++blk)
            proc.processBlock(buf, midi);
        const auto t1 = std::chrono::high_resolution_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double audioSec = static_cast<double>(numBlocks * blockSize) / sr;
        const double cpuPct = (elapsedSec / audioSec) * 100.0;
        const bool pass4 = (cpuPct < 25.0);
        allPassed &= pass4;
        std::cout << "[Gate 4] CPU Headroom: " << (pass4 ? "PASS" : "FAIL")
                  << " | cpu=" << std::setprecision(2) << cpuPct << "% (< 25%)\n";
    }

    // Gate 5: OutputSafetyGuard (finite + panic clamp)
    {
        nbundle::dsp::OutputSafetyGuard guard;
        guard.prepare(sr);
        juce::AudioBuffer<float> buf(2, 256);
        buf.clear();
        buf.setSample(0, 10, std::numeric_limits<float>::quiet_NaN());
        buf.setSample(1, 20, 100.0f);
        guard.process(buf);
        const bool pass5 = checkFinite(buf) && guard.getTrippedCount() >= 2;
        allPassed &= pass5;
        std::cout << "[Gate 5] OutputSafetyGuard: " << (pass5 ? "PASS" : "FAIL")
                  << " | trips=" << guard.getTrippedCount() << "\n";
    }

    // Gate 6: Unvoiced / Consonant Bypass
    {
        auto renderSibilant = [&](bool enableBypass, double& outErrRms, bool& outUnvoicedFlag)
        {
            NTuneAudioProcessor proc;
            proc.prepareToPlay(sr, blockSize);
            setParam(proc.getState(), NTune::params::kPower, 1.0f);
            setParam(proc.getState(), NTune::params::kScale, 0.0f);
            setParam(proc.getState(), NTune::params::kFormant, 7.0f);
            setParam(proc.getState(), NTune::params::kMix, 100.0f);
            setParam(proc.getState(), NTune::params::kUnvoicedBypass, enableBypass ? 1.0f : 0.0f);

            const int latency = proc.getDsp().getLatencySamples();
            constexpr int totalBlocks = 24;
            std::vector<float> dryHistory(static_cast<size_t>(totalBlocks * blockSize), 0.0f);
            std::vector<float> wetHistory(static_cast<size_t>(totalBlocks * blockSize), 0.0f);

            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            uint32_t rng = 0x12345678u;
            float prevNoise = 0.0f;

            for (int blk = 0; blk < totalBlocks; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    rng = rng * 1664525u + 1013904223u;
                    const float white = (static_cast<float>((rng >> 8) & 0xFFFFu) / 32768.0f) - 1.0f;
                    // High-pass differenced noise to simulate 's' / 'sh' sibilant consonant
                    const float sibilant = 0.20f * (white - prevNoise);
                    prevNoise = white;
                    dryHistory[static_cast<size_t>(blk * blockSize + i)] = sibilant;
                    buf.setSample(0, i, sibilant);
                    buf.setSample(1, i, sibilant);
                }
                proc.processBlock(buf, midi);
                for (int i = 0; i < blockSize; ++i)
                    wetHistory[static_cast<size_t>(blk * blockSize + i)] = buf.getSample(0, i);
            }

            outUnvoicedFlag = proc.getDsp().getMeterSnapshot().unvoiced;

            // Compare last 4 blocks against phase-matched dry signal (STUDIO LR4 crossover allpass)
            nbundle::dsp::Biquad64 refAp;
            refAp.setAllpass(sr, std::min(5000.0, sr * 0.35), 0.70710678);
            std::vector<float> dryRef(dryHistory.size(), 0.0f);
            for (size_t idx = 0; idx < dryHistory.size(); ++idx)
                dryRef[idx] = static_cast<float>(refAp.process(static_cast<double>(dryHistory[idx])));

            double diffSq = 0.0;
            double drySq = 0.0;
            const int startSample = (totalBlocks - 4) * blockSize;
            const int endSample = totalBlocks * blockSize;
            for (int idx = startSample; idx < endSample; ++idx)
            {
                const double d = static_cast<double>(dryRef[static_cast<size_t>(idx - latency)]);
                const double w = static_cast<double>(wetHistory[static_cast<size_t>(idx)]);
                diffSq += (w - d) * (w - d);
                drySq += d * d;
            }
            outErrRms = std::sqrt(diffSq / std::max(1.0e-12, drySq));
        };

        double errBypassOn = 1.0, errBypassOff = 0.0;
        bool uvOn = false, uvOff = false;
        renderSibilant(true, errBypassOn, uvOn);
        renderSibilant(false, errBypassOff, uvOff);

        const bool pass6 = uvOn && (errBypassOn < 0.15) && (errBypassOff > 0.35);
        allPassed &= pass6;
        std::cout << "[Gate 6] Unvoiced/Consonant Bypass: " << (pass6 ? "PASS" : "FAIL")
                  << " | unvoiced=" << (uvOn ? "true" : "false")
                  << ", relErrOn=" << std::setprecision(3) << errBypassOn
                  << ", relErrOff=" << errBypassOff << "\n";
    }

    // Gate 7: Custom Scale Mask (CUSTOM mode locking only C and G)
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);
        setParam(proc.getState(), NTune::params::kScale, static_cast<float>(NTune::params::kScaleCustom));
        setParam(proc.getState(), NTune::params::kScaleMask, static_cast<float>((1 << 0) | (1 << 7))); // C & G only
        setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
        setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
        setParam(proc.getState(), NTune::params::kVibrato, 0.0f);
        setParam(proc.getState(), NTune::params::kMix, 100.0f);

        // Feed A4 (440 Hz, MIDI 69): nearest in {C, G} is G4 (MIDI 67 = 392.00 Hz)
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::AudioBuffer<float> capture(2, blockSize * 8);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            if (blk >= 32)
            {
                const int off = (blk - 32) * blockSize;
                capture.copyFrom(0, off, buf, 0, 0, blockSize);
                capture.copyFrom(1, off, buf, 1, 0, blockSize);
            }
        }
        const auto m = proc.getDsp().getMeterSnapshot();
        const double outFreq = estimateDominantFreq(capture, sr);
        const bool pass7 = checkFinite(capture)
                        && std::abs(m.targetHz - 392.0) < 2.0
                        && std::abs(outFreq - 392.0) < 8.0;
        allPassed &= pass7;
        std::cout << "[Gate 7] Custom Scale Mask (C+G): " << (pass7 ? "PASS" : "FAIL")
                  << " | in=440Hz -> target=" << std::setprecision(2) << m.targetHz
                  << "Hz, outEst=" << outFreq << "Hz\n";
    }

    // Gate 8: Live Mode Low-Latency (~10-15 ms @ 48 kHz) + Clean Pitch Shifting
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);
        setParam(proc.getState(), NTune::params::kLiveMode, 1.0f);
        setParam(proc.getState(), NTune::params::kKey, 0.0f);
        setParam(proc.getState(), NTune::params::kScale, 1.0f); // C Major
        setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
        setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
        setParam(proc.getState(), NTune::params::kVibrato, 0.0f);
        setParam(proc.getState(), NTune::params::kMix, 100.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::AudioBuffer<float> capture(2, blockSize * 8);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 453.0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            if (blk >= 32)
            {
                const int off = (blk - 32) * blockSize;
                capture.copyFrom(0, off, buf, 0, 0, blockSize);
                capture.copyFrom(1, off, buf, 1, 0, blockSize);
            }
        }
        const int liveLat = proc.getDsp().getLatencySamples();
        const double outFreq = estimateDominantFreq(capture, sr);
        const bool pass8 = checkFinite(capture)
                        && liveLat >= 512 && liveLat <= 768
                        && std::abs(outFreq - 440.0) < 8.0;
        allPassed &= pass8;
        std::cout << "[Gate 8] Live Mode Low-Latency: " << (pass8 ? "PASS" : "FAIL")
                  << " | latency=" << liveLat << " smp (" << std::setprecision(2) << (liveLat * 1000.0 / sr)
                  << " ms), outEst=" << outFreq << "Hz\n";
    }

    // Gate 9: MIDI Input Target Mode (Monophonic Last-Note Priority)
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);
        setParam(proc.getState(), NTune::params::kMidiTarget, 1.0f);
        setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
        setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
        setParam(proc.getState(), NTune::params::kVibrato, 0.0f);
        setParam(proc.getState(), NTune::params::kMix, 100.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int blk = 0; blk < 30; ++blk)
        {
            midi.clear();
            if (blk == 0)
            {
                midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.8f), 0); // E4
                midi.addEvent(juce::MidiMessage::noteOn(1, 72, 0.9f), 4); // C5 (last-note wins)
            }
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
        }
        const auto m = proc.getDsp().getMeterSnapshot();
        const bool pass9 = checkFinite(buf)
                        && m.midiActive && m.midiNote == 72
                        && std::abs(m.targetHz - 523.25) < 2.0;
        allPassed &= pass9;
        std::cout << "[Gate 9] MIDI Target Override: " << (pass9 ? "PASS" : "FAIL")
                  << " | midiNote=" << m.midiNote << ", targetHz=" << std::setprecision(2) << m.targetHz << "Hz\n";
    }

    // Gate 10: Auto Key Detect (C Major phrase -> Key=0, Scale=1)
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);

        const std::array<double, 6> phraseHz { 261.63, 329.63, 392.00, 261.63, 293.66, 392.00 }; // C4 E4 G4 C4 D4 G4
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (size_t n = 0; n < phraseHz.size(); ++n)
        {
            for (int blk = 0; blk < 16; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float s = 0.45f * static_cast<float>(std::sin(ph));
                    ph += 2.0 * juce::MathConstants<double>::pi * phraseHz[n] / sr;
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
            }
        }
        int detKey = -1, detScale = -1;
        const bool ok = proc.getDsp().detectKeyAndScale(detKey, detScale);
        const bool pass10 = ok && detKey == 0 && detScale == 1;
        allPassed &= pass10;
        std::cout << "[Gate 10] Auto Key Detect: " << (pass10 ? "PASS" : "FAIL")
                  << " | detected=" << (ok ? NTune::params::kKeyNames[static_cast<size_t>(detKey)] : "--")
                  << " " << (ok ? NTune::params::kScaleNames[static_cast<size_t>(detScale)] : "--") << "\n";
    }

    // Gate 11: A4 Reference Calibration (432 Hz)
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);
        setParam(proc.getState(), NTune::params::kRefPitch, 432.0f);
        setParam(proc.getState(), NTune::params::kScale, 0.0f); // Chromatic
        setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
        setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
        setParam(proc.getState(), NTune::params::kVibrato, 0.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int blk = 0; blk < 30; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 432.0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
        }
        const auto m = proc.getDsp().getMeterSnapshot();
        const bool pass11 = checkFinite(buf)
                         && std::abs(m.targetHz - 432.0) < 2.0
                         && std::abs(m.centsError) < 5.0f;
        allPassed &= pass11;
        std::cout << "[Gate 11] A4 Ref Calibration (432 Hz): " << (pass11 ? "PASS" : "FAIL")
                  << " | targetHz=" << std::setprecision(2) << m.targetHz
                  << "Hz, centsErr=" << m.centsError << "ct\n";
    }

    // Gate 12: Tolerance / Deadzone (25 ct passes +15 ct untouched; 0 ct pulls to A4)
    {
        auto runTol = [&](float tolCt, float& outCorrCt, double& outTargetHz)
        {
            NTuneAudioProcessor proc;
            proc.prepareToPlay(sr, blockSize);
            setParam(proc.getState(), NTune::params::kPower, 1.0f);
            setParam(proc.getState(), NTune::params::kKey, 0.0f);
            setParam(proc.getState(), NTune::params::kScale, 0.0f); // Chromatic
            setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
            setParam(proc.getState(), NTune::params::kAmount, 100.0f);
            setParam(proc.getState(), NTune::params::kTolerance, tolCt);
            setParam(proc.getState(), NTune::params::kNoteTransition, 0.0f);
            setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
            setParam(proc.getState(), NTune::params::kVibrato, 0.0f);

            const double inHz = 440.0 * std::pow(2.0, 15.0 / 1200.0); // +15 ct sharp of A4
            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            double ph = 0.0;
            for (int blk = 0; blk < 30; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float s = 0.5f * static_cast<float>(std::sin(ph));
                    ph += 2.0 * juce::MathConstants<double>::pi * inHz / sr;
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
            }
            const auto m = proc.getDsp().getMeterSnapshot();
            outCorrCt = m.corrCents;
            outTargetHz = m.targetHz;
            return checkFinite(buf);
        };

        float corrTol25 = 0.0f, corrTol0 = 0.0f;
        double tgtTol25 = 0.0, tgtTol0 = 0.0;
        const bool finA = runTol(25.0f, corrTol25, tgtTol25);
        const bool finB = runTol(0.0f, corrTol0, tgtTol0);
        const bool pass12 = finA && finB
                         && std::abs(corrTol25) < 2.0f
                         && std::abs(corrTol0) > 10.0f
                         && std::abs(tgtTol0 - 440.0) < 2.0;
        allPassed &= pass12;
        std::cout << "[Gate 12] Tolerance Deadzone: " << (pass12 ? "PASS" : "FAIL")
                  << " | tol=25ct -> corr=" << std::setprecision(2) << corrTol25 << "ct"
                  << " | tol=0ct -> corr=" << corrTol0 << "ct (tgt=" << tgtTol0 << "Hz)\n";
    }

    // Gate 13: Correction Amount (50% pulls halfway; 0% bypasses pull)
    {
        auto runAmt = [&](float amtPct, float& outCorrCt, double& outTargetHz)
        {
            NTuneAudioProcessor proc;
            proc.prepareToPlay(sr, blockSize);
            setParam(proc.getState(), NTune::params::kPower, 1.0f);
            setParam(proc.getState(), NTune::params::kKey, 0.0f);
            setParam(proc.getState(), NTune::params::kScale, 1.0f); // C Major
            setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
            setParam(proc.getState(), NTune::params::kAmount, amtPct);
            setParam(proc.getState(), NTune::params::kTolerance, 0.0f);
            setParam(proc.getState(), NTune::params::kNoteTransition, 0.0f);
            setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
            setParam(proc.getState(), NTune::params::kVibrato, 0.0f);

            const double inHz = 440.0 * std::pow(2.0, 50.0 / 1200.0); // +50 ct sharp of A4
            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            double ph = 0.0;
            for (int blk = 0; blk < 30; ++blk)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const float s = 0.5f * static_cast<float>(std::sin(ph));
                    ph += 2.0 * juce::MathConstants<double>::pi * inHz / sr;
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
            }
            const auto m = proc.getDsp().getMeterSnapshot();
            outCorrCt = m.corrCents;
            outTargetHz = m.targetHz;
            return checkFinite(buf);
        };

        float corr50 = 0.0f, corr0 = 0.0f;
        double tgt50 = 0.0, tgt0 = 0.0;
        const bool finA = runAmt(50.0f, corr50, tgt50);
        const bool finB = runAmt(0.0f, corr0, tgt0);
        const bool pass13 = finA && finB
                         && corr50 < -18.0f && corr50 > -32.0f
                         && std::abs(corr0) < 2.0f;
        allPassed &= pass13;
        std::cout << "[Gate 13] Correction Amount (50% / 0%): " << (pass13 ? "PASS" : "FAIL")
                  << " | amt=50% -> corr=" << std::setprecision(2) << corr50 << "ct (tgt=" << tgt50 << "Hz)"
                  << " | amt=0% -> corr=" << corr0 << "ct\n";
    }

    // Gate 14: Note Transition (80 ms slews C4->E4 smoothly vs 0 ms instant snap)
    {
        auto runTrans = [&](float transMs, double& midTargetHz, double& endTargetHz)
        {
            NTuneAudioProcessor proc;
            proc.prepareToPlay(sr, blockSize);
            setParam(proc.getState(), NTune::params::kPower, 1.0f);
            setParam(proc.getState(), NTune::params::kKey, 0.0f);
            setParam(proc.getState(), NTune::params::kScale, 1.0f); // C Major
            setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
            setParam(proc.getState(), NTune::params::kAmount, 100.0f);
            setParam(proc.getState(), NTune::params::kTolerance, 0.0f);
            setParam(proc.getState(), NTune::params::kNoteTransition, transMs);
            setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
            setParam(proc.getState(), NTune::params::kVibrato, 0.0f);

            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            double ph = 0.0;
            // 20 blocks of C4 (261.63 Hz), then 25 blocks of E4 (329.63 Hz)
            for (int blk = 0; blk < 45; ++blk)
            {
                const double hz = (blk < 20) ? 261.63 : 329.63;
                for (int i = 0; i < blockSize; ++i)
                {
                    const float s = 0.5f * static_cast<float>(std::sin(ph));
                    ph += 2.0 * juce::MathConstants<double>::pi * hz / sr;
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                if (blk == 23) // ~32 ms after step to E4
                    midTargetHz = proc.getDsp().getMeterSnapshot().targetHz;
            }
            endTargetHz = proc.getDsp().getMeterSnapshot().targetHz;
            return checkFinite(buf);
        };

        double mid80 = 0.0, end80 = 0.0, mid0 = 0.0, end0 = 0.0;
        const bool finA = runTrans(80.0f, mid80, end80);
        const bool finB = runTrans(0.0f, mid0, end0);
        const bool pass14 = finA && finB
                         && mid80 > 268.0 && mid80 < 318.0
                         && std::abs(mid0 - 329.63) < 4.0
                         && std::abs(end80 - 329.63) < 6.0;
        allPassed &= pass14;
        std::cout << "[Gate 14] Note Transition (80 ms vs 0 ms): " << (pass14 ? "PASS" : "FAIL")
                  << " | 80ms mid=" << std::setprecision(2) << mid80 << "Hz end=" << end80 << "Hz"
                  << " | 0ms mid=" << mid0 << "Hz\n";
    }

    // Gate 15: HPR Breath Preservation in STUDIO mode on +7 st shifted breathy vocal
    {
        auto runBreathy = [&](bool liveMode, double& outHfCorr, double& outFundHz)
        {
            NTuneAudioProcessor proc;
            proc.prepareToPlay(sr, blockSize);
            setParam(proc.getState(), NTune::params::kPower, 1.0f);
            setParam(proc.getState(), NTune::params::kLiveMode, liveMode ? 1.0f : 0.0f);
            setParam(proc.getState(), NTune::params::kMidiTarget, 1.0f);
            setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
            setParam(proc.getState(), NTune::params::kAmount, 100.0f);
            setParam(proc.getState(), NTune::params::kTolerance, 0.0f);
            setParam(proc.getState(), NTune::params::kNoteTransition, 0.0f);
            setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
            setParam(proc.getState(), NTune::params::kVibrato, 0.0f);
            setParam(proc.getState(), NTune::params::kMix, 100.0f);

            const int latency = proc.getDsp().getLatencySamples();
            constexpr int totalBlocks = 48;
            std::vector<float> dryBreath(static_cast<size_t>(totalBlocks * blockSize), 0.0f);
            std::vector<float> wetFull(static_cast<size_t>(totalBlocks * blockSize), 0.0f);
            juce::AudioBuffer<float> wetCap(2, blockSize * 8);

            // 2nd-order HPF at 5 kHz to generate realistic vocal breath noise and to measure output HF
            nbundle::dsp::Biquad64 breathGenHp, wetMeasHp, dryMeasHp;
            breathGenHp.setHighpass(sr, 5200.0, 0.70710678);
            wetMeasHp.setHighpass(sr, 5200.0, 0.70710678);
            dryMeasHp.setHighpass(sr, 5200.0, 0.70710678);

            juce::AudioBuffer<float> buf(2, blockSize);
            juce::MidiBuffer midi;
            uint32_t rng = 0x5A3C9E17u;
            double ph = 0.0;

            for (int blk = 0; blk < totalBlocks; ++blk)
            {
                midi.clear();
                if (blk == 0)
                    midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.9f), 0); // E4 = 329.63 Hz (+7 st above A3=220 Hz)

                for (int i = 0; i < blockSize; ++i)
                {
                    // Voiced 220 Hz (A3) harmonic vocal + 5.2 kHz+ breath aspiration
                    const double voiced = 0.42 * std::sin(ph) + 0.16 * std::sin(2.0 * ph) + 0.08 * std::sin(3.0 * ph);
                    ph += 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;

                    rng = rng * 1664525u + 1013904223u;
                    const double white = (static_cast<double>((rng >> 8) & 0xFFFFu) / 32768.0) - 1.0;
                    const double breath = 0.09 * breathGenHp.process(white);

                    const float s = static_cast<float>(voiced + breath);
                    dryBreath[static_cast<size_t>(blk * blockSize + i)] = static_cast<float>(breath);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                proc.processBlock(buf, midi);
                for (int i = 0; i < blockSize; ++i)
                    wetFull[static_cast<size_t>(blk * blockSize + i)] = buf.getSample(0, i);
                if (blk >= totalBlocks - 8)
                {
                    const int off = (blk - (totalBlocks - 8)) * blockSize;
                    wetCap.copyFrom(0, off, buf, 0, 0, blockSize);
                    wetCap.copyFrom(1, off, buf, 1, 0, blockSize);
                }
            }

            // Compute normalized correlation between time-aligned dry breath and high-passed wet output
            // (accounting for LR4 crossover allpass group delay by searching small lag window +-8 samples)
            const int startIdx = (totalBlocks - 12) * blockSize;
            const int endIdx = totalBlocks * blockSize;
            std::vector<double> dHp(static_cast<size_t>(endIdx - startIdx), 0.0);
            std::vector<double> wHp(static_cast<size_t>(endIdx - startIdx), 0.0);
            for (int idx = startIdx; idx < endIdx; ++idx)
            {
                dHp[static_cast<size_t>(idx - startIdx)] = dryMeasHp.process(static_cast<double>(dryBreath[static_cast<size_t>(idx - latency)]));
                wHp[static_cast<size_t>(idx - startIdx)] = wetMeasHp.process(static_cast<double>(wetFull[static_cast<size_t>(idx)]));
            }
            double bestCorr = 0.0;
            const int N = static_cast<int>(dHp.size());
            for (int lag = -8; lag <= 8; ++lag)
            {
                double num = 0.0, dd = 0.0, ww = 0.0;
                for (int k = 16; k < N - 16; ++k)
                {
                    const double a = dHp[static_cast<size_t>(k)];
                    const double b = wHp[static_cast<size_t>(k + lag)];
                    num += a * b;
                    dd += a * a;
                    ww += b * b;
                }
                const double c = std::abs(num) / std::sqrt(std::max(1.0e-12, dd * ww));
                if (c > bestCorr) bestCorr = c;
            }
            outHfCorr = bestCorr;
            outFundHz = estimateDominantFreq(wetCap, sr);
            return checkFinite(wetCap);
        };

        double corrStudio = 0.0, fundStudio = 0.0;
        double corrLive = 0.0, fundLive = 0.0;
        const bool finS = runBreathy(false, corrStudio, fundStudio);
        const bool finL = runBreathy(true, corrLive, fundLive);
        const bool pass15 = finS && finL
                         && corrStudio > 0.70
                         && corrStudio > corrLive + 0.30
                         && std::abs(fundStudio - 329.63) < 10.0;
        allPassed &= pass15;
        std::cout << "[Gate 15] STUDIO HPR Breath Preservation (+7 st): " << (pass15 ? "PASS" : "FAIL")
                  << " | studioHfCorr=" << std::setprecision(3) << corrStudio
                  << " vs liveHfCorr=" << corrLive
                  << " | fundHz=" << std::setprecision(1) << fundStudio << "Hz\n";
    }

    // Gate 16: MIDI Pitch Bend (+2 st) & CC1 ModWheel Vibrato (5.5 Hz +/-50 ct)
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);
        setParam(proc.getState(), NTune::params::kMidiTarget, 1.0f);
        setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
        setParam(proc.getState(), NTune::params::kAmount, 100.0f);
        setParam(proc.getState(), NTune::params::kTolerance, 0.0f);
        setParam(proc.getState(), NTune::params::kNoteTransition, 0.0f);
        setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
        setParam(proc.getState(), NTune::params::kVibrato, 0.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;

        // Phase A: MIDI Note 69 (A4=440 Hz) + Pitch Bend full up (+2 st -> B4=493.88 Hz)
        for (int blk = 0; blk < 28; ++blk)
        {
            midi.clear();
            if (blk == 0)
            {
                midi.addEvent(juce::MidiMessage::noteOn(1, 69, 0.9f), 0);
                midi.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 0);
            }
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
        }
        const double bentTargetHz = proc.getDsp().getMeterSnapshot().targetHz;

        // Phase B: Center Pitch Bend + CC1 ModWheel = 127 (5.5 Hz +/-50 ct vibrato around 440 Hz)
        double minVibHz = 1.0e9, maxVibHz = 0.0;
        for (int blk = 0; blk < 36; ++blk)
        {
            midi.clear();
            if (blk == 0)
            {
                midi.addEvent(juce::MidiMessage::pitchWheel(1, 8192), 0);
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
            }
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 440.0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            if (blk >= 8)
            {
                const double thz = proc.getDsp().getMeterSnapshot().targetHz;
                if (thz < minVibHz) minVibHz = thz;
                if (thz > maxVibHz) maxVibHz = thz;
            }
        }
        const double vibSpreadCents = 1200.0 * std::log2(maxVibHz / std::max(1.0, minVibHz));
        const bool pass16 = checkFinite(buf)
                         && std::abs(bentTargetHz - 493.88) < 4.0
                         && vibSpreadCents > 70.0 && vibSpreadCents < 115.0;
        allPassed &= pass16;
        std::cout << "[Gate 16] MIDI Pitch Bend & ModWheel: " << (pass16 ? "PASS" : "FAIL")
                  << " | bend+2st=" << std::setprecision(2) << bentTargetHz << "Hz (exp 493.88)"
                  << " | modVibSpread=" << std::setprecision(1) << vibSpreadCents << "ct (exp ~100ct)\n";
    }

    // Gate 17: Phase-matched Mix 50% (zero 5 kHz comb notch) + LIVE/STUDIO click-free switch + Mono-in->Stereo-out
    {
        // (a) Mix = 50% at 5 kHz crossover (0 shift): output level must stay near unity (no comb notch)
        NTuneAudioProcessor procMix;
        procMix.prepareToPlay(sr, blockSize);
        setParam(procMix.getState(), NTune::params::kPower, 1.0f);
        setParam(procMix.getState(), NTune::params::kScale, static_cast<float>(NTune::params::kScaleBypass));
        setParam(procMix.getState(), NTune::params::kMix, 50.0f);

        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        double outRms5k = 0.0;
        for (int blk = 0; blk < 20; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 5000.0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            procMix.processBlock(buf, midi);
            if (blk == 19) outRms5k = bufferRms(buf);
        }
        const double expectedRms = 0.5 / std::sqrt(2.0);
        const bool noCombNotch = std::abs(outRms5k - expectedRms) < expectedRms * 0.12;

        // (b) STUDIO -> LIVE -> STUDIO mid-audio switch must not produce a silence dropout
        NTuneAudioProcessor procSw;
        procSw.prepareToPlay(sr, blockSize);
        setParam(procSw.getState(), NTune::params::kPower, 1.0f);
        setParam(procSw.getState(), NTune::params::kScale, 0.0f);
        setParam(procSw.getState(), NTune::params::kLiveMode, 0.0f);

        ph = 0.0;
        double minBlockRmsAfterSwitch = 1.0;
        for (int blk = 0; blk < 30; ++blk)
        {
            if (blk == 12) setParam(procSw.getState(), NTune::params::kLiveMode, 1.0f);
            if (blk == 20) setParam(procSw.getState(), NTune::params::kLiveMode, 0.0f);
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            procSw.processBlock(buf, midi);
            if (blk >= 12)
                minBlockRmsAfterSwitch = std::min(minBlockRmsAfterSwitch, bufferRms(buf));
        }
        const bool noDropout = checkFinite(buf) && minBlockRmsAfterSwitch > 0.20;

        const bool pass17 = noCombNotch && noDropout;
        allPassed &= pass17;
        std::cout << "[Gate 17] Mix Phase-Match & Live/Studio Xfade: " << (pass17 ? "PASS" : "FAIL")
                  << " | 5kHzMix50Rms=" << std::setprecision(3) << outRms5k << " (exp " << expectedRms << ")"
                  << " | minSwitchRms=" << minBlockRmsAfterSwitch << "\n";
    }

    // Gate 18: 4-Voice Polyphonic Harmony Engine & Just Intonation Microtonal Fine Cents
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);
        setParam(proc.getState(), NTune::params::kKey, 0.0f);   // C
        setParam(proc.getState(), NTune::params::kScale, 1.0f); // Major
        setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
        setParam(proc.getState(), NTune::params::kHumanize, 0.0f);
        setParam(proc.getState(), NTune::params::kVibrato, 0.0f);
        setParam(proc.getState(), NTune::params::kMix, 100.0f);

        // (a) Just Intonation: E4 (MIDI 64, major 3rd in C Major) shifts by -13.69 ct (~327.0 Hz vs 329.63 Hz)
        proc.getDsp().applyJustIntonationForKey(0);
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int blk = 0; blk < 30; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.5f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 329.63 / sr;
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
        }
        const double jiTargetHz = proc.getDsp().getMeterSnapshot().targetHz;
        const bool jiOk = std::abs(jiTargetHz - 327.03) < 1.2;

        // (b) 4-Voice Stereo Harmony (+4 st & +7 st panned L/R) adds stereo spread & energy cleanly
        proc.getDsp().clearPitchClassFineCents();
        proc.getDsp().setHarmonyMode(1); // Intervals
        proc.getDsp().setHarmonyMix(0.8f);
        proc.getDsp().setHarmonySpread(1.0f);
        proc.getDsp().setHarmonyVoiceInterval(0, 4.0f, 0.8f); // Left +4 st
        proc.getDsp().setHarmonyVoiceInterval(1, 7.0f, 0.8f); // Right +7 st
        double stereoDiff = 0.0;
        for (int blk = 0; blk < 30; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = 0.4f * static_cast<float>(std::sin(ph));
                ph += 2.0 * juce::MathConstants<double>::pi * 261.63 / sr; // C4
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            proc.processBlock(buf, midi);
            if (blk == 29)
            {
                for (int i = 0; i < blockSize; ++i)
                    stereoDiff += std::abs(buf.getSample(0, i) - buf.getSample(1, i));
            }
        }
        const bool harmOk = checkFinite(buf) && (stereoDiff > 1.5);
        const bool pass18 = jiOk && harmOk;
        allPassed &= pass18;
        std::cout << "[Gate 18] 4-Voice Harmony & Just Intonation: " << (pass18 ? "PASS" : "FAIL")
                  << " | JI_E4=" << std::setprecision(2) << jiTargetHz << "Hz (exp 327.03)"
                  << " | harmStereoDiff=" << stereoDiff << "\n";
    }

    // Gate 19: Melodyne-Style Graph Mode (Capture -> Auto-Segment -> Edit +2st/Split/Gain -> Timeline Playback -> State Round-Trip + APVTS Harmony/JI)
    {
        NTuneAudioProcessor proc;
        proc.prepareToPlay(sr, blockSize);
        setParam(proc.getState(), NTune::params::kPower, 1.0f);
        setParam(proc.getState(), NTune::params::kRetuneSpeed, 0.0f);
        setParam(proc.getState(), NTune::params::kMix, 100.0f);
        setParam(proc.getState(), NTune::params::kGraphCapture, 1.0f);

        // Phase A: Capture a 2-note phrase (0.0..0.35s = C4 261.63 Hz, 0.42..0.80s = E4 329.63 Hz)
        const int totalBlocks = 80; // ~0.85 s
        juce::AudioBuffer<float> buf(2, blockSize);
        juce::MidiBuffer midi;
        double ph = 0.0;
        for (int blk = 0; blk < totalBlocks; ++blk)
        {
            const double t0 = static_cast<double>(blk * blockSize) / sr;
            for (int i = 0; i < blockSize; ++i)
            {
                const double t = t0 + static_cast<double>(i) / sr;
                double s = 0.0;
                if (t >= 0.02 && t <= 0.35)
                {
                    ph += 2.0 * juce::MathConstants<double>::pi * 261.63 / sr;
                    s = 0.45 * std::sin(ph);
                }
                else if (t >= 0.42 && t <= 0.80)
                {
                    ph += 2.0 * juce::MathConstants<double>::pi * 329.63 / sr;
                    s = 0.45 * std::sin(ph);
                }
                buf.setSample(0, i, static_cast<float>(s));
                buf.setSample(1, i, static_cast<float>(s));
            }
            proc.getDsp().process(buf, midi, proc.getState(), t0);
        }

        setParam(proc.getState(), NTune::params::kGraphCapture, 0.0f);
        const int numBlobs = proc.getDsp().segmentCapturedPitchToBlobs(0.055f, 0.65f);
        auto blobs = proc.getDsp().getGraphBlobs();

        bool segOk = (numBlobs == 2)
                  && (std::abs(blobs[0].detectedMidi - 60.0f) < 0.5f)
                  && (std::abs(blobs[1].detectedMidi - 64.0f) < 0.5f);

        // Phase B: Edit Blob 0 up by +2 semitones (C4 -> D4 = 293.66 Hz) & -6 dB gain, and split Blob 1 into 2 halves
        bool editOk = false;
        double playbackD4Hz = 0.0;
        double playbackD4Rms = 0.0;
        bool stateBlobRoundTripOk = false;
        if (segOk)
        {
            const bool ed0 = proc.getDsp().editGraphBlob(0, 62.0f, 0.0f, 0.0f, 0.0f, -6.0f, false);
            const double mid1 = 0.5 * (blobs[1].startSec + blobs[1].endSec);
            const bool sp1 = proc.getDsp().splitGraphBlob(1, mid1);
            const auto afterSplit = proc.getDsp().getGraphBlobs();
            editOk = ed0 && sp1 && (afterSplit.size() == 3);

            // Persist & restore into a fresh processor to verify XML round-trip!
            juce::MemoryBlock stateBlob;
            proc.getStateInformation(stateBlob);
            NTuneAudioProcessor procRest;
            procRest.prepareToPlay(sr, blockSize);
            procRest.setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));
            const auto restBlobs = procRest.getDsp().getGraphBlobs();
            stateBlobRoundTripOk = (restBlobs.size() == 3) && (std::abs(restBlobs[0].targetMidi - 62.0f) < 0.01f);

            // Playback on restored processor in Graph Mode at Blob 0 timeline (0.05..0.32s)
            setParam(procRest.getState(), NTune::params::kGraphMode, 1.0f);
            setParam(procRest.getState(), NTune::params::kRetuneSpeed, 0.0f);
            setParam(procRest.getState(), NTune::params::kMix, 100.0f);
            juce::AudioBuffer<float> cap(2, blockSize * 8);
            double ph2 = 0.0;
            for (int blk = 0; blk < 30; ++blk)
            {
                const double t0 = 0.04 + static_cast<double>(blk * blockSize) / sr;
                for (int i = 0; i < blockSize; ++i)
                {
                    ph2 += 2.0 * juce::MathConstants<double>::pi * 261.63 / sr;
                    const float s = static_cast<float>(0.45 * std::sin(ph2));
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
                procRest.getDsp().process(buf, midi, procRest.getState(), t0);
                if (blk >= 20 && blk < 28)
                {
                    const int off = (blk - 20) * blockSize;
                    cap.copyFrom(0, off, buf, 0, 0, blockSize);
                    cap.copyFrom(1, off, buf, 1, 0, blockSize);
                }
            }
            playbackD4Hz = estimateDominantFreq(cap, sr);
            playbackD4Rms = bufferRms(cap);
        }

        // Phase C: Verify APVTS-exposed Just Intonation & Harmony Mode controls
        NTuneAudioProcessor procApvts;
        procApvts.prepareToPlay(sr, blockSize);
        setParam(procApvts.getState(), NTune::params::kPower, 1.0f);
        setParam(procApvts.getState(), NTune::params::kKey, 0.0f);
        setParam(procApvts.getState(), NTune::params::kScale, 1.0f);
        setParam(procApvts.getState(), NTune::params::kRetuneSpeed, 0.0f);
        setParam(procApvts.getState(), NTune::params::kJustIntonation, 1.0f);
        setParam(procApvts.getState(), NTune::params::kHarmonyMode, 1.0f);
        setParam(procApvts.getState(), NTune::params::kHarmonyMix, 80.0f);
        double ph3 = 0.0;
        double apvtsStereoDiff = 0.0;
        for (int blk = 0; blk < 28; ++blk)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                ph3 += 2.0 * juce::MathConstants<double>::pi * 329.63 / sr;
                const float s = static_cast<float>(0.40 * std::sin(ph3));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            procApvts.processBlock(buf, midi);
            if (blk == 27)
                for (int i = 0; i < blockSize; ++i)
                    apvtsStereoDiff += std::abs(buf.getSample(0, i) - buf.getSample(1, i));
        }
        const double apvtsJiHz = procApvts.getDsp().getMeterSnapshot().targetHz;
        const bool apvtsOk = (std::abs(apvtsJiHz - 327.03) < 1.5) && (apvtsStereoDiff > 1.2);

        const bool playOk = (std::abs(playbackD4Hz - 293.66) < 8.0) && (playbackD4Rms < 0.22);
        const bool pass19 = segOk && editOk && stateBlobRoundTripOk && playOk && apvtsOk;
        allPassed &= pass19;
        std::cout << "[Gate 19] Graph Mode + Note Blobs + APVTS Harmony/JI: " << (pass19 ? "PASS" : "FAIL")
                  << " | blobs=" << numBlobs << "->split3=" << (editOk ? "OK" : "NO")
                  << ", xmlRT=" << (stateBlobRoundTripOk ? "YES" : "NO")
                  << ", blob0(C4->D4)=" << std::setprecision(2) << playbackD4Hz << "Hz (rms=" << playbackD4Rms << ")"
                  << ", APVTS_JI=" << apvtsJiHz << "Hz, HarmDiff=" << apvtsStereoDiff << "\n";
    }

    std::cout << "======================================\n";
    std::cout << "OVERALL: " << (allPassed ? "ALL GATES PASSED" : "FAILED") << "\n";
    return allPassed ? 0 : 1;
}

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

            // Compare last 4 blocks against time-aligned dry signal
            double diffSq = 0.0;
            double drySq = 0.0;
            const int startSample = (totalBlocks - 4) * blockSize;
            const int endSample = totalBlocks * blockSize;
            for (int idx = startSample; idx < endSample; ++idx)
            {
                const double d = static_cast<double>(dryHistory[static_cast<size_t>(idx - latency)]);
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

    std::cout << "======================================\n";
    std::cout << "OVERALL: " << (allPassed ? "ALL GATES PASSED" : "FAILED") << "\n";
    return allPassed ? 0 : 1;
}

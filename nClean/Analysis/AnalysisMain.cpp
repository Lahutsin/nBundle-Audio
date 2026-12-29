#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <iomanip>
#include <limits>
#include <random>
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

juce::AudioBuffer<float> runProcessor(NCleanAudioProcessor& proc, const juce::AudioBuffer<float>& in, int blockSize = kBlock)
{
    juce::AudioBuffer<float> out(in.getNumChannels(), in.getNumSamples());
    out.clear();
    juce::MidiBuffer midi;
    const int total = in.getNumSamples();
    for (int pos = 0; pos < total; pos += blockSize)
    {
        const int n = std::min(blockSize, total - pos);
        juce::AudioBuffer<float> blk(in.getNumChannels(), n);
        for (int ch = 0; ch < in.getNumChannels(); ++ch)
            blk.copyFrom(ch, 0, in, ch, pos, n);
        proc.processBlock(blk, midi);
        for (int ch = 0; ch < in.getNumChannels(); ++ch)
            out.copyFrom(ch, pos, blk, ch, 0, n);
    }
    return out;
}

void setInitNeutral(NCleanAudioProcessor& proc)
{
    proc.setCurrentProgram(NClean::presets::kInitPresetIndex);
}

void fillStereoSine(juce::AudioBuffer<float>& buf, double freqHz, double amp, double sr, int start = 0, int count = -1)
{
    const int n = (count < 0) ? (buf.getNumSamples() - start) : std::min(count, buf.getNumSamples() - start);
    for (int i = 0; i < n; ++i)
    {
        const float v = static_cast<float>(amp * std::sin(2.0 * nbundle::dsp::kPi * freqHz * static_cast<double>(i) / sr));
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            buf.addSample(ch, start + i, v);
    }
}

void fillNoise(juce::AudioBuffer<float>& buf, double stdDev, uint32_t seed, bool pink = false)
{
    std::mt19937 rng(seed);
    std::normal_distribution<double> dist(0.0, 1.0);
    double b0 = 0.0, b1 = 0.0, b2 = 0.0;
    for (int i = 0; i < buf.getNumSamples(); ++i)
    {
        const double w = dist(rng);
        double v = w;
        if (pink)
        {
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            v = (b0 + b1 + b2 + w * 0.1848) * 0.28;
        }
        const float s = static_cast<float>(v * stdDev);
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            buf.addSample(ch, i, s);
    }
}
} // namespace

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (juce::String(argv[i]) == "--screenshot")
        {
            NCleanAudioProcessor proc;
            proc.prepareToPlay(kSr, kBlock);
            std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
            if (!ed) return 2;
            ed->setBounds(0, 0, ed->getWidth(), ed->getHeight());
            if (auto* ce = dynamic_cast<NCleanAudioProcessorEditor*>(ed.get()))
                ce->refreshVisualsNow();
            const juce::File outFile(argv[i + 1]);
            outFile.getParentDirectory().createDirectory();
            auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 2.0f);
            juce::PNGImageFormat png;
            juce::FileOutputStream fos(outFile);
            if (!fos.openedOk() || !fos.setPosition(0) || !fos.truncate().wasOk() || !png.writeImageToStream(img, fos)) return 3;
            std::cout << "Saved 2x UI screenshot to " << outFile.getFullPathName()
                      << " (" << img.getWidth() << "x" << img.getHeight() << ")\n";
            return 0;
        }
    }
    int passed = 0;
    constexpr int kTotalGates = 11;

    auto report = [&](int num, const char* name, bool ok, const std::string& detail)
    {
        std::cout << "[Gate " << std::setw(2) << num << "] " << (ok ? "PASS" : "FAIL")
                  << " | " << name << " -> " << detail << "\n";
        if (ok) ++passed;
    };

    //--------------------------------------------------------------------------
    // Gate 1: Unity Neutral Passthrough (COLA flatness < 0.05 dB + exact PDC)
    //--------------------------------------------------------------------------
    {
        NCleanAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        setInitNeutral(proc);

        const int pdc = proc.getLatencySamples();
        const int len = 16384;
        juce::AudioBuffer<float> in(2, len);
        in.clear();
        fillStereoSine(in, 250.0,  0.25, kSr);
        fillStereoSine(in, 1000.0, 0.25, kSr);
        fillStereoSine(in, 6000.0, 0.25, kSr);

        auto out = runProcessor(proc, in);

        double maxErr = 0.0;
        double sumIn = 0.0, sumOut = 0.0;
        for (int i = pdc + 2048; i < len - 512; ++i)
        {
            const double ref = static_cast<double>(in.getSample(0, i - pdc));
            const double got = static_cast<double>(out.getSample(0, i));
            maxErr = std::max(maxErr, std::abs(got - ref));
            sumIn += ref * ref;
            sumOut += got * got;
        }
        const double gainErrDb = std::abs(10.0 * std::log10(std::max(1e-18, sumOut) / std::max(1e-18, sumIn)));
        const bool ok = (pdc == NClean::kPdcSamples) && (gainErrDb < 0.05) && (maxErr < 1.0e-3);
        std::ostringstream os;
        os << "pdc=" << pdc << " smp, flatnessErr=" << std::fixed << std::setprecision(5) << gainErrDb
           << " dB, maxSampleErr=" << maxErr;
        report(1, "Unity Neutral Passthrough + Exact PDC", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 2: De-Hum 50 Hz & 60 Hz (> 25 dB notch on f0, 2f0, 3f0; 440 Hz < 0.5 dB loss)
    //--------------------------------------------------------------------------
    {
        auto testHum = [](int mode, double f0, double& minNotchDb, double& loss440Db)
        {
            NCleanAudioProcessor proc;
            proc.prepareToPlay(kSr, kBlock);
            setInitNeutral(proc);
            nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDeHumMode, static_cast<float>(mode));
            nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDeHumAmount, 95.0f);
            nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDeHumHarmonics, 6.0f);

            const int len = 48000;
            juce::AudioBuffer<float> in(2, len);
            in.clear();
            fillStereoSine(in, f0,       0.20, kSr);
            fillStereoSine(in, 2.0 * f0, 0.15, kSr);
            fillStereoSine(in, 3.0 * f0, 0.12, kSr);
            fillStereoSine(in, 440.0,    0.25, kSr);

            auto out = runProcessor(proc, in);
            const int start = 24000;
            const int cnt   = 19200;

            const double n1 = 20.0 * std::log10(0.20 / std::max(1e-7, goertzelAmp(out, 0, start, cnt, f0, kSr)));
            const double n2 = 20.0 * std::log10(0.15 / std::max(1e-7, goertzelAmp(out, 0, start, cnt, 2.0 * f0, kSr)));
            const double n3 = 20.0 * std::log10(0.12 / std::max(1e-7, goertzelAmp(out, 0, start, cnt, 3.0 * f0, kSr)));
            const double a440 = goertzelAmp(out, 0, start, cnt, 440.0, kSr);
            minNotchDb = std::min({ n1, n2, n3 });
            loss440Db  = std::abs(20.0 * std::log10(std::max(1e-7, a440) / 0.25));
        };

        double min50 = 0.0, loss50 = 0.0, min60 = 0.0, loss60 = 0.0;
        testHum(1, 50.0, min50, loss50);
        testHum(2, 60.0, min60, loss60);

        const bool ok = (min50 > 25.0) && (min60 > 25.0) && (loss50 < 0.5) && (loss60 < 0.5);
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "50Hz minNotch=" << min50 << " dB (440Hz loss=" << loss50 << " dB), "
           << "60Hz minNotch=" << min60 << " dB (440Hz loss=" << loss60 << " dB)";
        report(2, "Precision De-Hum 50 Hz & 60 Hz", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 3: Rumble HPF (30 Hz attenuated > 20 dB, 200 Hz preserved < 0.5 dB)
    //--------------------------------------------------------------------------
    {
        NCleanAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        setInitNeutral(proc);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kRumbleHz, 85.0f);

        const int len = 36000;
        juce::AudioBuffer<float> in(2, len);
        in.clear();
        fillStereoSine(in, 30.0,  0.30, kSr);
        fillStereoSine(in, 200.0, 0.30, kSr);

        auto out = runProcessor(proc, in);
        const double a30  = goertzelAmp(out, 0, 12000, 19200, 30.0, kSr);
        const double a200 = goertzelAmp(out, 0, 12000, 19200, 200.0, kSr);
        const double att30Db  = 20.0 * std::log10(0.30 / std::max(1e-7, a30));
        const double loss200Db = std::abs(20.0 * std::log10(std::max(1e-7, a200) / 0.30));

        const bool ok = (att30Db > 20.0) && (loss200Db < 0.5);
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "30Hz atten=" << att30Db << " dB, 200Hz loss=" << loss200Db << " dB";
        report(3, "Subsonic Rumble 24 dB/oct HPF", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 4: De-Click Impulse Suppression (> 12 dB click reduction, 1 kHz THD < 0.5%)
    //--------------------------------------------------------------------------
    {
        NCleanAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        setInitNeutral(proc);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDeClickAmount, 100.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDeClickSens, 70.0f);

        const int pdc = proc.getLatencySamples();
        const int len = 24000;
        juce::AudioBuffer<float> cleanSine(2, len);
        cleanSine.clear();
        fillStereoSine(cleanSine, 1000.0, 0.40, kSr);

        juce::AudioBuffer<float> clicked = cleanSine;
        const std::array<int, 4> clickPos { 8000, 11000, 14000, 17000 };
        // Inject 1-sample and 3-sample clicks
        for (size_t idx = 0; idx < clickPos.size(); ++idx)
        {
            const int p = clickPos[idx];
            if (idx % 2 == 0)
            {
                clicked.addSample(0, p, 0.55f);
                clicked.addSample(1, p, 0.55f);
            }
            else
            {
                clicked.addSample(0, p,     0.35f);
                clicked.addSample(0, p + 1, 0.55f);
                clicked.addSample(0, p + 2, 0.35f);
                clicked.addSample(1, p,     0.35f);
                clicked.addSample(1, p + 1, 0.55f);
                clicked.addSample(1, p + 2, 0.35f);
            }
        }

        auto out = runProcessor(proc, clicked);

        // Measure peak click residual vs raw click height
        double rawClickErr = 0.0, outClickErr = 0.0;
        for (int p : clickPos)
        {
            for (int d = -2; d <= 4; ++d)
            {
                rawClickErr = std::max(rawClickErr, static_cast<double>(std::abs(clicked.getSample(0, p + d) - cleanSine.getSample(0, p + d))));
                outClickErr = std::max(outClickErr, static_cast<double>(std::abs(out.getSample(0, p + pdc + d) - cleanSine.getSample(0, p + d))));
            }
        }
        const double clickRedDb = 20.0 * std::log10(std::max(1e-7, rawClickErr) / std::max(1e-7, outClickErr));

        // Measure 1 kHz sine THD in clean click-free region (exact integer cycles: 4800 smp = 100 cycles @ 48 kHz)
        const int thdStart = 2000 + pdc;
        const int thdLen   = 4800;
        const double fund  = goertzelAmp(out, 0, thdStart, thdLen, 1000.0, kSr);
        double harmSq = 0.0;
        for (int h = 2; h <= 6; ++h)
        {
            const double ha = goertzelAmp(out, 0, thdStart, thdLen, 1000.0 * static_cast<double>(h), kSr);
            harmSq += ha * ha;
        }
        const double thdPct = (std::sqrt(harmSq) / std::max(1e-7, fund)) * 100.0;

        const bool ok = (clickRedDb > 12.0) && (thdPct < 0.5);
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "clickRed=" << clickRedDb << " dB, clean1kHz THD=" << std::setprecision(4) << thdPct << "%";
        report(4, "Zero-Latency De-Click + Sine Purity", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 5: Learned Spectral De-Noise (> 18 dB noise reduction, 1k + 2.5k < 1.5 dB loss)
    //--------------------------------------------------------------------------
    {
        NCleanAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        setInitNeutral(proc);

        // Phase A: Learn stationary pink/white noise floor (0.8s)
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDenoiseMode, 1.0f); // LEARNED
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kLearnNoise, 1.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDenoiseReduction, 28.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDenoiseThresh, 1.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kSmoothness, 45.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kVoiceFocus, 40.0f);

        juce::AudioBuffer<float> learnBuf(2, 38400);
        learnBuf.clear();
        fillNoise(learnBuf, 0.035, 1337, true);
        (void)runProcessor(proc, learnBuf);

        // Stop Learning & run test signal: 0.7s noise-only pause -> 0.8s (1 kHz + 2.5 kHz tone + noise) -> 0.7s pause
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kLearnNoise, 0.0f);

        const int pdc = proc.getLatencySamples();
        const int total = 48000 * 2 + 12000;
        juce::AudioBuffer<float> testIn(2, total);
        testIn.clear();
        fillNoise(testIn, 0.035, 4242, true);
        fillStereoSine(testIn, 1000.0, 0.30, kSr, 33600, 38400);
        fillStereoSine(testIn, 2500.0, 0.25, kSr, 33600, 38400);

        auto out = runProcessor(proc, testIn);

        // Noise reduction in final pause (after tones finish)
        const double noiseInRms  = rmsRange(testIn, 0, 82000, 16000);
        const double noiseOutRms = rmsRange(out,    0, 82000 + pdc, 16000);
        const double noiseRedDb  = 20.0 * std::log10(std::max(1e-7, noiseInRms) / std::max(1e-7, noiseOutRms));

        // Tone preservation during tone segment
        const double a1k = goertzelAmp(out, 0, 42000 + pdc, 24000, 1000.0, kSr);
        const double a2k5 = goertzelAmp(out, 0, 42000 + pdc, 24000, 2500.0, kSr);
        const double loss1k = std::abs(20.0 * std::log10(std::max(1e-7, a1k) / 0.30));
        const double loss2k5 = std::abs(20.0 * std::log10(std::max(1e-7, a2k5) / 0.25));

        const bool ok = proc.getDsp().hasLearnedNoiseProfile() && (noiseRedDb > 18.0) && (loss1k < 1.5) && (loss2k5 < 1.5);
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "noiseRed=" << noiseRedDb << " dB, 1kHz loss=" << loss1k << " dB, 2.5kHz loss=" << loss2k5 << " dB";
        report(5, "Learned Spectral De-Noise (MMSE-LSA)", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 6: Adaptive Spectral De-Noise (> 12 dB SNR improvement without clicking Learn)
    //--------------------------------------------------------------------------
    {
        NCleanAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        setInitNeutral(proc);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDenoiseMode, 0.0f); // ADAPTIVE
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDenoiseReduction, 24.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDenoiseThresh, 1.5f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kSmoothness, 50.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kVoiceFocus, 45.0f);

        const int pdc = proc.getLatencySamples();
        const int total = 48000 * 3;
        juce::AudioBuffer<float> in(2, total);
        in.clear();
        fillNoise(in, 0.030, 9999, false); // Stationary white hiss
        // Add vocal-like tone bursts in middle
        fillStereoSine(in, 800.0,  0.30, kSr, 48000, 36000);
        fillStereoSine(in, 1600.0, 0.20, kSr, 48000, 36000);

        auto out = runProcessor(proc, in);

        const double inNoiseRms  = rmsRange(in,  0, 100000, 24000);
        const double outNoiseRms = rmsRange(out, 0, 100000 + pdc, 24000);
        const double inSigRms    = rmsRange(in,  0, 56000, 20000);
        const double outSigRms   = rmsRange(out, 0, 56000 + pdc, 20000);

        const double snrInDb  = 20.0 * std::log10(std::max(1e-7, inSigRms) / std::max(1e-7, inNoiseRms));
        const double snrOutDb = 20.0 * std::log10(std::max(1e-7, outSigRms) / std::max(1e-7, outNoiseRms));
        const double snrGainDb = snrOutDb - snrInDb;

        const bool ok = (snrGainDb > 12.0);
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "SNR in=" << snrInDb << " dB -> out=" << snrOutDb << " dB (gain=+" << snrGainDb << " dB)";
        report(6, "Adaptive Spectral De-Noise (Minimum-Statistics)", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 7: Spectral De-Reverb (reduces reverb tail > 8 dB, preserves direct burst < 1.5 dB)
    //--------------------------------------------------------------------------
    {
        NCleanAudioProcessor proc;
        proc.prepareToPlay(kSr, kBlock);
        setInitNeutral(proc);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDereverbAmount, 85.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDereverbTailMs, 500.0f);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDereverbFocus, 50.0f);

        const int pdc = proc.getLatencySamples();
        const int total = 48000;
        juce::AudioBuffer<float> in(2, total);
        in.clear();

        // Synthesize realistic dry vocal/percussion burst (20 ms at sample 8000) + diffuse exponential reverb tail (RT60 = 500 ms)
        std::mt19937 rng(777);
        std::normal_distribution<double> dist(0.0, 1.0);
        const int burstStart = 8000;
        const int burstLen   = 960; // 20 ms direct burst
        const double tauAmp  = (0.500 / 6.907755) * kSr; // RT60 = 500 ms amplitude decay

        for (int i = burstStart; i < total; ++i)
        {
            const int rel = i - burstStart;
            double s = 0.0;
            if (rel < burstLen)
            {
                const double env = std::sin(nbundle::dsp::kPi * static_cast<double>(rel) / static_cast<double>(burstLen));
                s += env * (0.45 * std::sin(2.0 * nbundle::dsp::kPi * 600.0 * rel / kSr)
                          + 0.35 * std::sin(2.0 * nbundle::dsp::kPi * 1500.0 * rel / kSr)
                          + 0.20 * dist(rng));
            }
            if (rel >= burstLen)
            {
                const double tailEnv = 0.22 * std::exp(-static_cast<double>(rel - burstLen) / tauAmp);
                s += tailEnv * (0.55 * std::sin(2.0 * nbundle::dsp::kPi * 600.0 * rel / kSr)
                              + 0.45 * std::sin(2.0 * nbundle::dsp::kPi * 1500.0 * rel / kSr)
                              + 0.40 * dist(rng));
            }
            in.setSample(0, i, static_cast<float>(s));
            in.setSample(1, i, static_cast<float>(s));
        }

        auto out = runProcessor(proc, in);

        const double directInRms  = rmsRange(in,  0, burstStart, burstLen);
        const double directOutRms = rmsRange(out, 0, burstStart + pdc, burstLen);
        const double directLossDb = std::abs(20.0 * std::log10(std::max(1e-7, directOutRms) / std::max(1e-7, directInRms)));

        // Measure late reverb tail (60 ms .. 360 ms after burst)
        const int tailStart = burstStart + burstLen + 2880;
        const int tailLen   = 14400;
        const double tailInRms  = rmsRange(in,  0, tailStart, tailLen);
        const double tailOutRms = rmsRange(out, 0, tailStart + pdc, tailLen);
        const double tailRedDb  = 20.0 * std::log10(std::max(1e-7, tailInRms) / std::max(1e-7, tailOutRms));

        const bool ok = (tailRedDb > 8.0) && (directLossDb < 1.5);
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "tailRed=" << tailRedDb << " dB, directBurstLoss=" << directLossDb << " dB";
        report(7, "Spectral De-Reverb (Late Tail Suppression)", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 8: DIFF (Delta) Audition Accuracy (equals dryAligned - clean)
    //--------------------------------------------------------------------------
    {
        auto buildSignal = []()
        {
            juce::AudioBuffer<float> buf(2, 32768);
            buf.clear();
            fillNoise(buf, 0.04, 2026, false);
            fillStereoSine(buf, 60.0,  0.20, kSr);
            fillStereoSine(buf, 880.0, 0.30, kSr);
            return buf;
        };

        auto in = buildSignal();

        NCleanAudioProcessor procClean, procDiff;
        procClean.prepareToPlay(kSr, kBlock);
        procDiff.prepareToPlay(kSr, kBlock);

        auto configure = [](NCleanAudioProcessor& p, int listen)
        {
            setInitNeutral(p);
            nbundle::dsp::setParamPlain(p.getState(), NClean::params::kRumbleHz, 65.0f);
            nbundle::dsp::setParamPlain(p.getState(), NClean::params::kDeHumMode, 2.0f);
            nbundle::dsp::setParamPlain(p.getState(), NClean::params::kDeHumAmount, 80.0f);
            nbundle::dsp::setParamPlain(p.getState(), NClean::params::kDenoiseReduction, 18.0f);
            nbundle::dsp::setParamPlain(p.getState(), NClean::params::kListenMode, static_cast<float>(listen));
        };
        configure(procClean, 0); // CLEAN
        configure(procDiff,  1); // DIFF

        auto outClean = runProcessor(procClean, in);
        auto outDiff  = runProcessor(procDiff, in);

        const int pdc = procClean.getLatencySamples();
        double maxErr = 0.0;
        double diffRmsSum = 0.0;
        int cnt = 0;
        for (int i = pdc + 4096; i < in.getNumSamples() - 512; ++i)
        {
            const double expected = static_cast<double>(in.getSample(0, i - pdc) - outClean.getSample(0, i));
            const double actual   = static_cast<double>(outDiff.getSample(0, i));
            maxErr = std::max(maxErr, std::abs(actual - expected));
            diffRmsSum += actual * actual;
            ++cnt;
        }
        const double diffRms = std::sqrt(diffRmsSum / std::max(1, cnt));
        const bool ok = (maxErr < 1.0e-3) && (diffRms > 0.02);
        std::ostringstream os;
        os << std::fixed << std::setprecision(5)
           << "maxErr=" << maxErr << ", diffRms=" << std::setprecision(4) << diffRms;
        report(8, "DIFF (Delta) Audition Exactness", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 9: Mono-in -> Stereo-out Bus Handling & Oversized Block Chunking (2048 when prepared for 512)
    //--------------------------------------------------------------------------
    {
        NCleanAudioProcessor proc;
        juce::AudioProcessor::BusesLayout monoToStereo;
        monoToStereo.inputBuses.add(juce::AudioChannelSet::mono());
        monoToStereo.outputBuses.add(juce::AudioChannelSet::stereo());
        const bool layoutSupported = proc.isBusesLayoutSupported(monoToStereo);
        const bool layoutApplied = proc.setBusesLayout(monoToStereo);

        proc.prepareToPlay(kSr, 512); // Prepared for 512
        setInitNeutral(proc);
        nbundle::dsp::setParamPlain(proc.getState(), NClean::params::kDenoiseReduction, 10.0f);

        const int bigBlock = 2048; // 4x larger than prepared block size!
        const int total = 8192;
        juce::AudioBuffer<float> in(2, total);
        in.clear();
        // Put signal ONLY on ch 0 (ch 1 left silent to verify mono->stereo copy)
        for (int i = 0; i < total; ++i)
            in.setSample(0, i, static_cast<float>(0.35 * std::sin(2.0 * nbundle::dsp::kPi * 440.0 * i / kSr)));

        auto out = runProcessor(proc, in, bigBlock);
        const int pdc = proc.getLatencySamples();
        double maxLrDiff = 0.0;
        bool allFinite = true;
        for (int i = pdc + 512; i < total; ++i)
        {
            const float l = out.getSample(0, i);
            const float r = out.getSample(1, i);
            if (!std::isfinite(l) || !std::isfinite(r))
                allFinite = false;
            maxLrDiff = std::max(maxLrDiff, static_cast<double>(std::abs(l - r)));
        }
        const double outRmsR = rmsRange(out, 1, pdc + 1024, 4096);
        const bool ok = layoutSupported && layoutApplied && allFinite && (maxLrDiff < 1.0e-5) && (outRmsR > 0.15);
        std::ostringstream os;
        os << "layoutOK=" << (layoutSupported && layoutApplied ? "YES" : "NO")
           << ", oversized2048=OK, maxLRDiff=" << std::scientific << maxLrDiff
           << ", ch1Rms=" << std::fixed << std::setprecision(3) << outRmsR;
        report(9, "Mono->Stereo Bus & Oversized 2048-smp Block", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 10: State Round-Trip (Learned Profile B64) + NaN/Inf SafetyGuard + CPU Headroom (< 4% RT)
    //--------------------------------------------------------------------------
    {
        NCleanAudioProcessor procA;
        procA.prepareToPlay(kSr, kBlock);
        setInitNeutral(procA);
        nbundle::dsp::setParamPlain(procA.getState(), NClean::params::kRumbleHz, 90.0f);
        nbundle::dsp::setParamPlain(procA.getState(), NClean::params::kDeHumMode, 2.0f);
        nbundle::dsp::setParamPlain(procA.getState(), NClean::params::kDenoiseMode, 1.0f);
        nbundle::dsp::setParamPlain(procA.getState(), NClean::params::kLearnNoise, 1.0f);
        nbundle::dsp::setParamPlain(procA.getState(), NClean::params::kDenoiseReduction, 22.0f);

        juce::AudioBuffer<float> learnBuf(2, 16384);
        learnBuf.clear();
        fillNoise(learnBuf, 0.05, 555, true);
        (void)runProcessor(procA, learnBuf);
        nbundle::dsp::setParamPlain(procA.getState(), NClean::params::kLearnNoise, 0.0f);

        std::array<float, NClean::kNumBins> origPsd {};
        double origSr = 0.0;
        const bool hadOrig = procA.getDsp().getLearnedNoiseProfile(origPsd, origSr);

        juce::MemoryBlock stateBlob;
        procA.getStateInformation(stateBlob);

        NCleanAudioProcessor procB;
        procB.prepareToPlay(kSr, kBlock);
        procB.setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));

        std::array<float, NClean::kNumBins> restPsd {};
        double restSr = 0.0;
        const bool hadRest = procB.getDsp().getLearnedNoiseProfile(restPsd, restSr);

        double maxProfileDiff = 0.0;
        if (hadOrig && hadRest)
        {
            for (size_t k = 0; k < origPsd.size(); ++k)
                maxProfileDiff = std::max(maxProfileDiff, static_cast<double>(std::abs(origPsd[k] - restPsd[k])));
        }
        const float restRumble = nbundle::dsp::loadFloat(procB.getState(), NClean::params::kRumbleHz, 0.0f);
        const float restRed    = nbundle::dsp::loadFloat(procB.getState(), NClean::params::kDenoiseReduction, 0.0f);
        const bool stateOk = hadOrig && hadRest && (maxProfileDiff < 1.0e-6)
                          && (std::abs(restRumble - 90.0f) < 0.5f)
                          && (std::abs(restRed - 22.0f) < 0.2f);

        // NaN / Inf SafetyGuard verification
        juce::AudioBuffer<float> poison(2, 1024);
        poison.clear();
        poison.setSample(0, 100, std::numeric_limits<float>::quiet_NaN());
        poison.setSample(1, 200, std::numeric_limits<float>::infinity());
        poison.setSample(0, 300, 128.0f);
        juce::MidiBuffer midi;
        procB.processBlock(poison, midi);
        bool finiteOk = true;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < poison.getNumSamples(); ++i)
                if (!std::isfinite(poison.getSample(ch, i)))
                    finiteOk = false;

        // CPU Headroom Benchmark (full 3-stage active processing on 5 seconds of stereo 48 kHz audio)
        NCleanAudioProcessor procCpu;
        procCpu.prepareToPlay(kSr, kBlock);
        procCpu.setCurrentProgram(1); // Podcast Home Room (all 3 stages active!)
        nbundle::dsp::setParamPlain(procCpu.getState(), NClean::params::kDeHumMode, 2.0f);
        nbundle::dsp::setParamPlain(procCpu.getState(), NClean::params::kDeHumAmount, 85.0f);

        constexpr double kBenchSec = 5.0;
        const int benchSamples = static_cast<int>(kSr * kBenchSec);
        juce::AudioBuffer<float> benchBlk(2, kBlock);
        benchBlk.clear();
        fillNoise(benchBlk, 0.03, 888, true);
        fillStereoSine(benchBlk, 440.0, 0.25, kSr);

        const auto t0 = std::chrono::steady_clock::now();
        for (int pos = 0; pos < benchSamples; pos += kBlock)
        {
            juce::AudioBuffer<float> tmp = benchBlk;
            procCpu.processBlock(tmp, midi);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        const double cpuPct = (elapsedSec / kBenchSec) * 100.0;

        const bool ok = stateOk && finiteOk && (cpuPct < 4.0);
        std::ostringstream os;
        os << "stateOK=" << (stateOk ? "YES" : "NO")
           << ", profileErr=" << std::scientific << maxProfileDiff
           << ", NaN/InfGuard=" << (finiteOk ? "OK" : "FAIL")
           << ", CPU=" << std::fixed << std::setprecision(2) << cpuPct << "% RT";
        report(10, "State Round-Trip + SafetyGuard + CPU Headroom", ok, os.str());
    }

    //--------------------------------------------------------------------------
    // Gate 11: RX/Clarity Breakthrough — De-Clip + De-Plosive + Neural Voice + 5-Band Curve
    //--------------------------------------------------------------------------
    {
        // A) Cubic Hermite De-Clip: restore hard-clipped 440 Hz sine (0.85 clipped at +-0.45)
        NCleanAudioProcessor procClip;
        procClip.prepareToPlay(kSr, kBlock);
        setInitNeutral(procClip);
        nbundle::dsp::setParamPlain(procClip.getState(), NClean::params::kDeClipAmount, 100.0f);
        nbundle::dsp::setParamPlain(procClip.getState(), NClean::params::kDeClipThresh, -7.0f); // ~0.447

        const int clipLen = 24000;
        juce::AudioBuffer<float> clipIn(2, clipLen);
        clipIn.clear();
        for (int i = 0; i < clipLen; ++i)
        {
            const float raw = static_cast<float>(0.85 * std::sin(2.0 * nbundle::dsp::kPi * 440.0 * i / kSr));
            const float c = std::clamp(raw, -0.45f, 0.45f);
            clipIn.setSample(0, i, c);
            clipIn.setSample(1, i, c);
        }
        auto clipOut = runProcessor(procClip, clipIn);
        const int pdc = procClip.getLatencySamples();

        auto measureThd440 = [](const juce::AudioBuffer<float>& b, int start, int count)
        {
            const double f1 = goertzelAmp(b, 0, start, count, 440.0, kSr);
            double hSq = 0.0;
            for (int h = 2; h <= 7; ++h)
            {
                const double ha = goertzelAmp(b, 0, start, count, 440.0 * h, kSr);
                hSq += ha * ha;
            }
            return (std::sqrt(hSq) / std::max(1e-7, f1)) * 100.0;
        };
        const double thdIn  = measureThd440(clipIn,  4000, 12000);
        const double thdOut = measureThd440(clipOut, 4000 + pdc, 12000);
        float clipOutPeak = 0.0f;
        for (int i = 4000 + pdc; i < 16000 + pdc; ++i)
            clipOutPeak = std::max(clipOutPeak, std::abs(clipOut.getSample(0, i)));
        const bool deClipOk = (clipOutPeak > 0.62f) && (thdOut < thdIn * 0.55);

        // B) Dynamic De-Plosive: 55 Hz air-blast bursts over 800 Hz vocal tone
        NCleanAudioProcessor procPlos;
        procPlos.prepareToPlay(kSr, kBlock);
        setInitNeutral(procPlos);
        nbundle::dsp::setParamPlain(procPlos.getState(), NClean::params::kDePlosiveAmount, 100.0f);

        const int plosLen = 48000;
        juce::AudioBuffer<float> plosIn(2, plosLen);
        plosIn.clear();
        fillStereoSine(plosIn, 800.0, 0.20, kSr);
        const int burstStart = 20000;
        const int burstCount = 2400; // 50 ms plosive air-blast
        for (int i = 0; i < burstCount; ++i)
        {
            const double env = std::sin(nbundle::dsp::kPi * static_cast<double>(i) / static_cast<double>(burstCount));
            const float p = static_cast<float>(0.65 * env * std::sin(2.0 * nbundle::dsp::kPi * 55.0 * i / kSr));
            plosIn.addSample(0, burstStart + i, p);
            plosIn.addSample(1, burstStart + i, p);
        }
        auto plosOut = runProcessor(procPlos, plosIn);
        const double plos55In  = goertzelAmp(plosIn,  0, burstStart, burstCount, 55.0, kSr);
        const double plos55Out = goertzelAmp(plosOut, 0, burstStart + pdc, burstCount, 55.0, kSr);
        const double plosRedDb = 20.0 * std::log10(std::max(1e-7, plos55In) / std::max(1e-7, plos55Out));
        const double voc800Out = goertzelAmp(plosOut, 0, 8000 + pdc, 9600, 800.0, kSr);
        const double voc800LossDb = std::abs(20.0 * std::log10(std::max(1e-7, voc800Out) / 0.20));
        const bool dePlosiveOk = (plosRedDb > 7.5) && (voc800LossDb < 1.0);

        // C) Neural Voice Mode (DENOISE MODE = 2) vs Non-Stationary Noise Bursts + 5-Band Threshold Curve
        NCleanAudioProcessor procNeural;
        procNeural.prepareToPlay(kSr, kBlock);
        setInitNeutral(procNeural);
        nbundle::dsp::setParamPlain(procNeural.getState(), NClean::params::kDenoiseMode, 2.0f); // NEURAL
        nbundle::dsp::setParamPlain(procNeural.getState(), NClean::params::kDenoiseReduction, 28.0f);
        nbundle::dsp::setParamPlain(procNeural.getState(), NClean::params::kDenoiseThresh, 0.0f);
        nbundle::dsp::setParamPlain(procNeural.getState(), NClean::params::kSmoothness, 40.0f);

        const int nLen = 48000 * 2; // 2.0s
        juce::AudioBuffer<float> nIn(2, nLen);
        nIn.clear();
        // Segment 1 (0.15..0.75s): Harmonic voiced phrase (F0=180 Hz + 6 harmonics)
        for (int h = 1; h <= 6; ++h)
            fillStereoSine(nIn, 180.0 * h, 0.16 / std::sqrt(static_cast<double>(h)), kSr, 7200, 28800);
        // Segment 2 (1.05..1.65s): Sudden non-stationary broadband noise burst during pause!
        {
            std::mt19937 rng(31415);
            std::normal_distribution<double> dist(0.0, 0.08);
            for (int i = 50400; i < 79200; ++i)
            {
                const float w = static_cast<float>(dist(rng));
                nIn.setSample(0, i, w);
                nIn.setSample(1, i, w);
            }
        }
        auto nOut = runProcessor(procNeural, nIn);
        const double voiceInRms  = rmsRange(nIn,  0, 12000, 20000);
        const double voiceOutRms = rmsRange(nOut, 0, 12000 + pdc, 20000);
        const double voiceLossDb = std::abs(20.0 * std::log10(std::max(1e-7, voiceOutRms) / std::max(1e-7, voiceInRms)));

        const double burstInRms  = rmsRange(nIn,  0, 56000, 20000);
        const double burstOutRms = rmsRange(nOut, 0, 56000 + pdc, 20000);
        const double burstRedDb  = 20.0 * std::log10(std::max(1e-7, burstInRms) / std::max(1e-7, burstOutRms));
        const bool neuralOk = (burstRedDb > 14.0) && (voiceLossDb < 2.5);

        // D) 5-Band Spectral Threshold Shaping: boosting band 3 (4 kHz) increases 4 kHz attenuation
        auto runBandCurve = [](float band3OffsetDb)
        {
            NCleanAudioProcessor p;
            p.prepareToPlay(kSr, kBlock);
            setInitNeutral(p);
            nbundle::dsp::setParamPlain(p.getState(), NClean::params::kDenoiseMode, 0.0f);
            nbundle::dsp::setParamPlain(p.getState(), NClean::params::kDenoiseReduction, 24.0f);
            p.getDsp().setBandThresholdOffsetDb(3, band3OffsetDb);
            juce::AudioBuffer<float> buf(2, 48000);
            buf.clear();
            fillNoise(buf, 0.04, 505, false);
            fillStereoSine(buf, 4000.0, 0.012, kSr, 24000, 20000);
            auto out = runProcessor(p, buf);
            return goertzelAmp(out, 0, 30000 + p.getLatencySamples(), 12000, 4000.0, kSr);
        };
        const double a4kLoose = runBandCurve(-10.0f);
        const double a4kTight = runBandCurve(14.0f);
        const double bandCurveDeltaDb = 20.0 * std::log10(std::max(1e-7, a4kLoose) / std::max(1e-7, a4kTight));
        const bool bandCurveOk = (bandCurveDeltaDb > 3.0);

        const bool ok = deClipOk && dePlosiveOk && neuralOk && bandCurveOk;
        std::ostringstream os;
        os << std::fixed << std::setprecision(2)
           << "DeClip(pk=" << clipOutPeak << ", THD " << thdIn << "%->" << thdOut << "%), "
           << "DePlos(55Hz=-" << plosRedDb << "dB, 800HzLoss=" << voc800LossDb << "dB), "
           << "Neural(burst=-" << burstRedDb << "dB, voiceLoss=" << voiceLossDb << "dB), "
           << "5Band4kDelta=" << bandCurveDeltaDb << "dB";
        report(11, "De-Clip + De-Plosive + Neural Voice + 5-Band Threshold", ok, os.str());
    }

    std::cout << "\n=== nClean Verification Summary: " << passed << " / " << kTotalGates << " PASS ===\n";
    return (passed == kTotalGates) ? 0 : 1;
}

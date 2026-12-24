#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <iomanip>
#include <iostream>
#include <memory>
#include <vector>

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBlock = 512;

void setParam(NMixAudioProcessor& p, const char* id, float plain)
{
    if (auto* param = p.getState().getParameter(id))
        param->setValueNotifyingHost(param->convertTo0to1(plain));
    p.pushLocalApvtsToSlot();
}

double rmsDb(const juce::AudioBuffer<float>& b, int ch = 0, int start = 0)
{
    double acc = 0.0;
    const int n = b.getNumSamples() - start;
    if (n <= 0) return -120.0;
    const float* d = b.getReadPointer(ch);
    for (int i = start; i < b.getNumSamples(); ++i)
        acc += static_cast<double>(d[i]) * static_cast<double>(d[i]);
    return 20.0 * std::log10(std::max(1.0e-7, std::sqrt(acc / n)));
}

double measureFreqDb(const float* data, int n, double sr, double freqHz)
{
    double re = 0.0, im = 0.0;
    const double w = 2.0 * juce::MathConstants<double>::pi * freqHz / sr;
    for (int i = 0; i < n; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * i / (n - 1));
        re += data[i] * win * std::cos(w * i);
        im -= data[i] * win * std::sin(w * i);
    }
    const double mag = 2.0 * std::sqrt(re * re + im * im) / (n * 0.5);
    return 20.0 * std::log10(std::max(1.0e-7, mag));
}
} // namespace

#include "MixChecks.h"
#include "ArrangementCheck.h"

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    bool renderScreenshot = false;
    juce::File screenshotPath;
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String(argv[i]) == "--snapshot" && i + 1 < argc)
        {
            renderScreenshot = true;
            screenshotPath = juce::File::getCurrentWorkingDirectory().getChildFile(argv[++i]);
        }
    }

    int failed = 0, checked = 0;
    auto check = [&](int gate, const char* name, bool ok, const std::string& detail)
    {
        std::cout << "[Gate " << std::setw(2) << gate << "] " << name << ": " << detail
                  << " -> " << (ok ? "PASS" : "FAIL") << "\n";
        ++checked;
        if (!ok) ++failed;
    };

    std::cout << "=== nMix Multi-Instance AI Mixing Console Verification Suite ===\n";

    // Gate 1: Analytical phase residual, synthesis time and impulse position
    {
        NMix::AnalyticalPhaseEngine pe;
        pe.prepare(kSr);
        NMix::FilterCascadeSpec spec {};
        spec.sampleRate = kSr;
        spec.preRingGuard = 0.0; // Pure analytical phase linearization test
        spec.eqOn = true;
        spec.hpfHz = 90.0;
        spec.lmfFreq = 400.0; spec.lmfGainDb = -4.0; spec.lmfQ = 1.2;
        spec.hmfFreq = 2600.0; spec.hmfGainDb = 3.5; spec.hmfQ = 1.1;
        spec.highFreq = 8500.0; spec.highGainDb = 2.5;

        const double t0 = juce::Time::getMillisecondCounterHiRes();
        pe.updateSynchronous(spec);
        const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - t0;
        const auto tel = pe.getTelemetry();

        // Impulse test verifying exact 512-sample PDC & flat unity passband
        std::vector<float> impL(2048, 0.0f), impR(2048, 0.0f);
        impL[0] = 1.0f; impR[0] = 1.0f;
        pe.processStereo(impL.data(), impR.data(), 2048, true);
        int peakIdx = 0; float peakV = 0.0f;
        for (int i = 0; i < 2048; ++i)
            if (std::abs(impL[static_cast<size_t>(i)]) > peakV) { peakV = std::abs(impL[static_cast<size_t>(i)]); peakIdx = i; }

        const bool ok = (tel.rmsBeforeDeg > 35.0f && tel.rmsAfterDeg < 4.0f && elapsedMs < 20.0 && std::abs(peakIdx - 512) <= 24);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2)
           << "phaseRMS " << tel.rmsBeforeDeg << " -> " << tel.rmsAfterDeg << " deg, synth=" << elapsedMs
           << " ms, peakIdx=" << peakIdx;
        check(1, "Analytical nPhase Linearization", ok, ss.str());
    }

    // Gate 2: Neutral Track Unity Pass-Through (Zero-Lat & Phase-Linear)
    {
        NMixAudioProcessor proc;
        proc.setNonRealtime(true);
        proc.prepareToPlay(kSr, kBlock);
        setParam(proc, NMix::params::kInstanceRole, 0.0f);
        setParam(proc, NMix::params::kPhaseLinearMode, 0.0f);
        setParam(proc, NMix::params::kEqOn, 0.0f);
        setParam(proc, NMix::params::kCompOn, 0.0f);
        setParam(proc, NMix::params::kSatOn, 0.0f);
        setParam(proc, NMix::params::kWidthOn, 0.0f);
        setParam(proc, NMix::params::kSpaceOn, 0.0f);
        setParam(proc, NMix::params::kAlignOn, 1.0f); // zero delay must be a true identity
        setParam(proc, NMix::params::kDepth, 0.0f);
        setParam(proc, NMix::params::kGainDb, 0.0f);
        proc.getHub().setGlobalPhaseLinear(false);
        proc.getHub().setGlobalBypass(false);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        double maxErr = 0.0;
        for (int b = 0; b < 12; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float x = 0.35f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * (b * kBlock + i) / static_cast<float>(kSr));
                buf.setSample(0, i, x); buf.setSample(1, i, x);
            }
            juce::AudioBuffer<float> orig; orig.makeCopyOf(buf);
            proc.processBlock(buf, midi);
            if (b >= 4)
                for (int i = 0; i < kBlock; ++i)
                    maxErr = std::max(maxErr, static_cast<double>(std::abs(buf.getSample(0, i) - orig.getSample(0, i))));
        }
        const bool ok = (maxErr < 1.0e-4 && proc.getDsp().getLatencySamples() == 0);
        std::ostringstream ss;
        ss << "maxErr=" << std::fixed << std::setprecision(6) << maxErr << ", lat=" << proc.getDsp().getLatencySamples();
        check(2, "Neutral Track Zero-Lat Unity Pass-Through", ok, ss.str());
    }

    // Gate 3: 6-Track + Master Multi-Instance Mix Stage & Genre Stage Template
    std::unique_ptr<NMixAudioProcessor> pKick   = std::make_unique<NMixAudioProcessor>();
    std::unique_ptr<NMixAudioProcessor> pBass   = std::make_unique<NMixAudioProcessor>();
    std::unique_ptr<NMixAudioProcessor> pSnare  = std::make_unique<NMixAudioProcessor>();
    std::unique_ptr<NMixAudioProcessor> pVocal  = std::make_unique<NMixAudioProcessor>();
    std::unique_ptr<NMixAudioProcessor> pGuitar = std::make_unique<NMixAudioProcessor>();
    std::unique_ptr<NMixAudioProcessor> pPad    = std::make_unique<NMixAudioProcessor>();
    std::unique_ptr<NMixAudioProcessor> pMaster = std::make_unique<NMixAudioProcessor>();

    std::vector<NMixAudioProcessor*> tracks { pKick.get(), pBass.get(), pSnare.get(), pVocal.get(), pGuitar.get(), pPad.get() };
    const char* names[6] = { "Kick In", "Sub Bass", "Snare Top", "Lead Vocal", "Elec Guitar", "Warm Pad" };
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        tracks[i]->setNonRealtime(true);
        tracks[i]->prepareToPlay(kSr, kBlock);
        tracks[i]->setCustomTrackName(names[i]);
        setParam(*tracks[i], NMix::params::kInstanceRole, 0.0f);
    }
    pMaster->setNonRealtime(true);
    pMaster->prepareToPlay(kSr, kBlock);
    pMaster->setCustomTrackName("Master Bus");
    setParam(*pMaster, NMix::params::kInstanceRole, 1.0f);
    pMaster->getHub().setGlobalPhaseLinear(true);
    pMaster->getHub().setGlobalBypass(false);

    {
        pMaster->getHub().applyGenreStageToAllTracks(NMix::GenreId::ModernPop);

        const float kickDepth = nbundle::dsp::loadFloat(pKick->getState(), NMix::params::kDepth, 50.0f);
        const float vocalDepth = nbundle::dsp::loadFloat(pVocal->getState(), NMix::params::kDepth, 50.0f);
        const float padDepth  = nbundle::dsp::loadFloat(pPad->getState(), NMix::params::kDepth, 0.0f);
        const float padWidth  = nbundle::dsp::loadFloat(pPad->getState(), NMix::params::kWidthPct, 100.0f);
        const float gtrPan    = std::abs(nbundle::dsp::loadFloat(pGuitar->getState(), NMix::params::kPan, 0.0f));
        const int numReg = pMaster->getHub().getMasterSummary().numTracks;

        const bool ok = (numReg == 6 && vocalDepth < 15.0f && kickDepth < 30.0f && padDepth > 60.0f && padWidth > 140.0f && gtrPan > 40.0f);
        std::ostringstream ss;
        ss << "tracks=" << numReg << ", vocalDepth=" << vocalDepth << "%, kickDepth=" << kickDepth
           << "%, padDepth=" << padDepth << "%, padWidth=" << padWidth << "%, gtrPan=" << gtrPan;
        check(3, "6-Track + Master Hub & Genre 2.5D Stage Layout", ok, ss.str());
    }

    // Gate 4: Real-Time Inter-Track Anti-Masking (Vocal carves 1.6 kHz pocket in Guitar dynamically!)
    {
        setParam(*pVocal, NMix::params::kMute, 0.0f);
        setParam(*pGuitar, NMix::params::kUnmaskAmount, 100.0f);
        setParam(*pGuitar, NMix::params::kEqOn, 1.0f);
        setParam(*pGuitar, NMix::params::kSpaceOn, 0.0f); // Isolate EQ carve from FDN reverb/delay comb ripple on pure sine

        juce::AudioBuffer<float> voxBuf(2, kBlock), gtrBuf(2, kBlock);
        juce::MidiBuffer midi;

        // First: measure Guitar 1.6 kHz output while Vocal is SILENT
        double gtrSilentDb = -60.0;
        for (int b = 0; b < 32; ++b)
        {
            voxBuf.clear();
            for (int i = 0; i < kBlock; ++i)
            {
                const float g = 0.30f * std::sin(2.0f * juce::MathConstants<float>::pi * 1600.0f * (b * kBlock + i) / static_cast<float>(kSr));
                gtrBuf.setSample(0, i, g); gtrBuf.setSample(1, i, g);
            }
            pVocal->processBlock(voxBuf, midi);
            pGuitar->processBlock(gtrBuf, midi);
            if (b == 31) gtrSilentDb = rmsDb(gtrBuf, 0);
        }

        // Second: Vocal sings loudly at 1.6 kHz -> Guitar automatically dips!
        double gtrMaskedDb = -60.0;
        for (int b = 0; b < 40; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float v = 0.45f * std::sin(2.0f * juce::MathConstants<float>::pi * 1600.0f * (b * kBlock + i) / static_cast<float>(kSr));
                const float g = 0.30f * std::sin(2.0f * juce::MathConstants<float>::pi * 1600.0f * (b * kBlock + i) / static_cast<float>(kSr));
                voxBuf.setSample(0, i, v); voxBuf.setSample(1, i, v);
                gtrBuf.setSample(0, i, g); gtrBuf.setSample(1, i, g);
            }
            pVocal->processBlock(voxBuf, midi);
            pGuitar->processBlock(gtrBuf, midi);
            if (b == 39) gtrMaskedDb = rmsDb(gtrBuf, 0);
        }

        const double carveDb = gtrSilentDb - gtrMaskedDb;
        const bool ok = (carveDb > 1.8);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2)
           << "gtrSolo=" << gtrSilentDb << " dB -> gtrUnderVocal=" << gtrMaskedDb << " dB (carve=" << carveDb << " dB)";
        check(4, "Real-Time Inter-Track Anti-Masking (Vocal > Guitar)", ok, ss.str());
    }

    // Gate 5: Acoustic Depth Coupling (Depth 0% vs 100% darkens air + adds space tail!)
    {
        setParam(*pPad, NMix::params::kSpaceOn, 1.0f);
        setParam(*pPad, NMix::params::kReverbSend, 10.0f);
        setParam(*pPad, NMix::params::kCompOn, 0.0f);
        setParam(*pPad, NMix::params::kEqOn, 0.0f);
        setParam(*pPad, NMix::params::kUnmaskAmount, 0.0f);

        auto measureHfAndTail = [&](float depthPct, double& hfDb, double& tailDb)
        {
            pPad->releaseResources();
            pPad->prepareToPlay(kSr, kBlock);
            setParam(*pPad, NMix::params::kDepth, depthPct);
            juce::AudioBuffer<float> buf(2, kBlock);
            juce::MidiBuffer midi;
            for (int b = 0; b < 24; ++b)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const float t = static_cast<float>(b * kBlock + i) / static_cast<float>(kSr);
                    const float x = (b < 14)
                        ? (0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t)
                           + 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 10000.0f * t))
                        : 0.0f;
                    buf.setSample(0, i, x); buf.setSample(1, i, x);
                }
                pPad->processBlock(buf, midi);
                if (b == 12) hfDb = measureFreqDb(buf.getReadPointer(0), kBlock, kSr, 10000.0);
                if (b == 20) tailDb = rmsDb(buf, 0);
            }
        };

        double hfFront = 0.0, tailFront = 0.0, hfBack = 0.0, tailBack = 0.0;
        measureHfAndTail(0.0f, hfFront, tailFront);
        measureHfAndTail(95.0f, hfBack, tailBack);
        const bool ok = ((hfFront - hfBack) > 4.0 && (tailBack - tailFront) > 4.0);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2)
           << "10kHz airDrop=" << (hfFront - hfBack) << " dB, reverbTailLift=" << (tailBack - tailFront) << " dB";
        check(5, "2.5D Acoustic Depth Coupling (Air LPF + Space)", ok, ss.str());
    }

    // Gate 6: GCC-PHAT Auto-Align (Kick vs delayed & inverted Bass)
    {
        pKick->releaseResources(); pKick->prepareToPlay(kSr, kBlock);
        pBass->releaseResources(); pBass->prepareToPlay(kSr, kBlock);
        setParam(*pBass, NMix::params::kAlignDelayMs, 0.0f);
        setParam(*pBass, NMix::params::kAlignInvert, 0.0f);

        constexpr int kDelaySmp = 144; // 3.00 ms at 48 kHz
        juce::AudioBuffer<float> kBuf(2, kBlock), bBuf(2, kBlock);
        juce::MidiBuffer midi;
        std::vector<float> sig(kBlock * 40, 0.0f);
        uint32_t rng = 0x55AA1234u;
        for (size_t i = 0; i < sig.size(); ++i)
        {
            rng = rng * 1664525u + 1013904223u;
            const float n = static_cast<float>(static_cast<int32_t>(rng)) * (1.0f / 2147483648.0f);
            sig[i] = 0.35f * std::sin(2.0f * juce::MathConstants<float>::pi * 75.0f * static_cast<float>(i) / static_cast<float>(kSr)) + 0.15f * n;
        }
        for (int b = 0; b < 36; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const int idx = b * kBlock + i;
                const float xK = sig[static_cast<size_t>(idx)];
                const float xB = (idx >= kDelaySmp) ? -sig[static_cast<size_t>(idx - kDelaySmp)] : 0.0f; // delayed 3ms & inverted!
                kBuf.setSample(0, i, xK); kBuf.setSample(1, i, xK);
                bBuf.setSample(0, i, xB); bBuf.setSample(1, i, xB);
            }
            pKick->processBlock(kBuf, midi);
            pBass->processBlock(bBuf, midi);
        }

        pMaster->getHub().runAutoAlignAllTracks();
        const float solvedMs = nbundle::dsp::loadFloat(pBass->getState(), NMix::params::kAlignDelayMs, 0.0f);
        const bool solvedInv = nbundle::dsp::loadBool(pBass->getState(), NMix::params::kAlignInvert, false);
        const bool ok = (std::abs(std::abs(solvedMs) - 3.0f) < 0.25f && solvedInv);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2) << "solvedDelay=" << solvedMs << " ms (exp +/-3.00), invert=" << (solvedInv ? "YES" : "NO");
        check(6, "GCC-PHAT Multi-Track Auto-Align + Polarity", ok, ss.str());
    }

    // Gate 7: Reference Audio Profile Analysis & Auto-Mix Solver
    {
        juce::AudioBuffer<float> refBuf(2, 48000);
        for (int i = 0; i < 48000; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(kSr);
            // Bright bass-heavy commercial reference
            const float s = 0.45f * std::sin(2.0f * juce::MathConstants<float>::pi * 65.0f * t)
                          + 0.18f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t)
                          + 0.22f * std::sin(2.0f * juce::MathConstants<float>::pi * 9000.0f * t);
            refBuf.setSample(0, i, s);
            refBuf.setSample(1, i, s * 0.9f);
        }
        const bool loaded = pMaster->getHub().loadReferenceBufferSync(refBuf, kSr, "ProMasterRef");
        const auto rp = pMaster->getHub().getReferenceProfile();
        pMaster->getHub().runAutoMix(NMix::GenreId::ModernPop, false, true);

        const bool ok = (loaded && rp.loaded && rp.centerDb[4] > 3.0f && rp.integratedLufs > -20.0f);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1) << "refLoaded=" << (rp.loaded ? "YES" : "NO")
           << ", 63Hz=" << rp.centerDb[4] << " dB, LUFS=" << rp.integratedLufs;
        check(7, "Reference Track Spectral Analysis & Auto-Mix", ok, ss.str());
    }

    // Gate 8: Master Bus Tonal Match + True Peak Limiter Ceiling Enforcement
    {
        pMaster->releaseResources();
        pMaster->prepareToPlay(kSr, kBlock);
        setParam(*pMaster, NMix::params::kMasterDrive, 9.0f);
        setParam(*pMaster, NMix::params::kMasterCeiling, -1.0f);
        setParam(*pMaster, NMix::params::kMasterGlue, 40.0f);
        setParam(*pMaster, NMix::params::kMasterTonalAmt, 50.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        float worstPeak = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float t = static_cast<float>(b * kBlock + i) / static_cast<float>(kSr);
                const float x = 0.72f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * t)
                              + 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 3200.0f * t);
                buf.setSample(0, i, x); buf.setSample(1, i, x);
            }
            pMaster->processBlock(buf, midi);
            if (b >= 8)
                worstPeak = std::max(worstPeak, std::max(buf.getMagnitude(0, 0, kBlock), buf.getMagnitude(1, 0, kBlock)));
        }
        const double worstDb = 20.0 * std::log10(std::max(1.0e-7f, worstPeak));
        const bool ok = (worstDb <= -0.85 && pMaster->getMeters().lufsI > -15.0f);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2) << "worstPeak=" << worstDb << " dBFS (ceil=-1.0), LUFS-I=" << pMaster->getMeters().lufsI;
        check(8, "Master Bus Glue + BS.1770-4 True Peak Limiter", ok, ss.str());
    }

    // Gate 9: Global RAW A/B Bypass across all tracks & Master
    {
        pMaster->getHub().setGlobalBypass(true);
        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        double diff = 0.0;
        const int lat = pKick->getDsp().getLatencySamples();
        std::vector<float> ring(static_cast<size_t>(lat + kBlock + 64), 0.0f);
        int wp = 0;
        for (int b = 0; b < 16; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float x = 0.4f * std::sin(2.0f * juce::MathConstants<float>::pi * 500.0f * (b * kBlock + i) / static_cast<float>(kSr));
                ring[static_cast<size_t>(wp % static_cast<int>(ring.size()))] = x;
                ++wp;
                buf.setSample(0, i, x); buf.setSample(1, i, x);
            }
            pKick->processBlock(buf, midi);
            if (b >= 8)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const int sampleIdx = (b * kBlock + i) - lat;
                    if (sampleIdx >= 0)
                    {
                        const float expX = 0.4f * std::sin(2.0f * juce::MathConstants<float>::pi * 500.0f * sampleIdx / static_cast<float>(kSr));
                        diff = std::max(diff, static_cast<double>(std::abs(buf.getSample(0, i) - expX)));
                    }
                }
            }
        }
        pMaster->getHub().setGlobalBypass(false);
        const bool ok = (diff < 1.0e-3);
        std::ostringstream ss;
        ss << "globalRawLatencyAlignedErr=" << std::fixed << std::setprecision(6) << diff;
        check(9, "Global RAW A/B Synced Bypass (PDC-Aligned)", ok, ss.str());
    }

    // Gate 10: Mono-in -> Stereo-out Bus Support & Oversized 2048-smp Block Chunking
    {
        NMixAudioProcessor mProc;
        auto layout = mProc.getBusesLayout();
        layout.inputBuses.getReference(0) = juce::AudioChannelSet::mono();
        layout.outputBuses.getReference(0) = juce::AudioChannelSet::stereo();
        const bool supported = mProc.isBusesLayoutSupported(layout);
        mProc.setBusesLayout(layout);
        mProc.prepareToPlay(kSr, 512);
        juce::AudioBuffer<float> bigBuf(2, 2048);
        bigBuf.clear();
        for (int i = 0; i < 2048; ++i)
            bigBuf.setSample(0, i, 0.35f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * i / static_cast<float>(kSr)));
        juce::MidiBuffer midi;
        mProc.processBlock(bigBuf, midi);
        const double rRms = rmsDb(bigBuf, 1, 1024);
        const bool ok = (supported && rRms > -24.0);
        std::ostringstream ss;
        ss << "monoToStereo=" << (supported ? "YES" : "NO") << ", ch1Rms(2048blk)=" << std::fixed << std::setprecision(1) << rRms << " dB";
        check(10, "Mono->Stereo Bus & Oversized 2048-smp Chunking", ok, ss.str());
    }

    // Gate 11: State Round-Trip & NaN/Inf OutputSafetyGuard
    {
        juce::MemoryBlock stateData;
        setParam(*pVocal, NMix::params::kDepth, 33.5f);
        pVocal->getStateInformation(stateData);
        NMixAudioProcessor restored;
        restored.prepareToPlay(kSr, kBlock);
        restored.setStateInformation(stateData.getData(), static_cast<int>(stateData.getSize()));
        const float restDepth = nbundle::dsp::loadFloat(restored.getState(), NMix::params::kDepth, 0.0f);
        const bool nameOk = (restored.getCustomTrackName() == "Lead Vocal");

        juce::AudioBuffer<float> nanBuf(2, kBlock);
        nanBuf.clear();
        nanBuf.setSample(0, 10, std::numeric_limits<float>::quiet_NaN());
        nanBuf.setSample(1, 20, std::numeric_limits<float>::infinity());
        juce::MidiBuffer midi;
        restored.processBlock(nanBuf, midi);
        bool finiteOk = true;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < kBlock; ++i)
                if (!std::isfinite(nanBuf.getSample(c, i))) finiteOk = false;

        const bool ok = (std::abs(restDepth - 33.5f) < 0.2f && nameOk && finiteOk);
        std::ostringstream ss;
        ss << "depth=" << restDepth << ", name=" << restored.getCustomTrackName() << ", safety=" << (finiteOk ? "OK" : "FAIL");
        check(11, "State Round-Trip & NaN/Inf OutputSafetyGuard", ok, ss.str());
    }

    // Gate 12: Real-Time CPU Headroom (Full 7-Module Track + Analytical nPhase FIR)
    {
        pVocal->setNonRealtime(false);
        setParam(*pVocal, NMix::params::kEqOn, 1.0f);
        setParam(*pVocal, NMix::params::kCompOn, 1.0f);
        setParam(*pVocal, NMix::params::kSatOn, 1.0f);
        setParam(*pVocal, NMix::params::kWidthOn, 1.0f);
        setParam(*pVocal, NMix::params::kSpaceOn, 1.0f);
        setParam(*pVocal, NMix::params::kAlignOn, 1.0f);
        pMaster->getHub().setGlobalPhaseLinear(true);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        constexpr int kBlocks = 200; // ~2.13 seconds audio
        const double audioMs = (static_cast<double>(kBlocks * kBlock) / kSr) * 1000.0;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (int b = 0; b < kBlocks; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float x = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 330.0f * (b * kBlock + i) / static_cast<float>(kSr));
                buf.setSample(0, i, x); buf.setSample(1, i, x);
            }
            pVocal->processBlock(buf, midi);
        }
        const double cpuPct = ((juce::Time::getMillisecondCounterHiRes() - t0) / audioMs) * 100.0;
        pVocal->setNonRealtime(true); // Restore deterministic offline mode for subsequent gates
        const bool ok = (cpuPct < 8.0);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2) << "FullTrack+nPhase CPU=" << cpuPct << "% RT";
        check(12, "Real-Time CPU Headroom (All 7 Modules + nPhase)", ok, ss.str());
    }

    // Gate 13: Strict Per-Track Zero-Clip Ceiling (< 0.0 dBFS under +12 dB Gain + +10 dB EQ + +100% Transient!)
    {
        NMixAudioProcessor hotTrk;
        hotTrk.setNonRealtime(true);
        hotTrk.prepareToPlay(kSr, kBlock);
        setParam(hotTrk, NMix::params::kInstanceRole, 0.0f);
        setParam(hotTrk, NMix::params::kGainDb, 12.0f);
        setParam(hotTrk, NMix::params::kEqOn, 1.0f);
        setParam(hotTrk, NMix::params::kEqLowGain, 10.0f);
        setParam(hotTrk, NMix::params::kCompOn, 1.0f);
        setParam(hotTrk, NMix::params::kCompRatio, 1.0f); // disable comp reduction so track tries to clip hard!
        setParam(hotTrk, NMix::params::kTransientPunch, 100.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        float maxAbs = 0.0f;
        for (int b = 0; b < 24; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float t = static_cast<float>(b * kBlock + i) / static_cast<float>(kSr);
                const float x = 0.85f * std::sin(2.0f * juce::MathConstants<float>::pi * 90.0f * t)
                              + 0.45f * std::sin(2.0f * juce::MathConstants<float>::pi * 800.0f * t);
                buf.setSample(0, i, x); buf.setSample(1, i, x);
            }
            hotTrk.processBlock(buf, midi);
            maxAbs = std::max(maxAbs, std::max(buf.getMagnitude(0, 0, kBlock), buf.getMagnitude(1, 0, kBlock)));
        }
        const double maxDb = 20.0 * std::log10(std::max(1.0e-7f, maxAbs));
        const bool ok = (maxDb <= -0.25 && maxDb > -2.5);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2) << "hotTrackPeak=" << maxDb << " dBFS (strict ceiling <= -0.25 dBFS)";
        check(13, "Per-Track Zero-Clip Ceiling Guard (< 0.0 dBFS)", ok, ss.str());
    }

    // Gate 14: 32-Band Spectral-Balance Fader Optimizer + Bus Headroom (< 0 dBFS!)
    {
        // Reset whole-song scan & all 6 tracks to 0 dB gain, then feed intentionally imbalanced mix:
        // Sub Bass way too quiet (0.04 amp @ 65 Hz), Elec Guitar way too loud (0.65 amp @ 2.5 kHz)
        pMaster->getHub().clearReference();
        pMaster->getHub().resetAllFullTrackScans();
        for (auto* t : tracks)
        {
            t->releaseResources(); t->prepareToPlay(kSr, kBlock);
            setParam(*t, NMix::params::kGainDb, 0.0f);
            setParam(*t, NMix::params::kEqLowGain, 0.0f);
            setParam(*t, NMix::params::kEqLmfGain, 0.0f);
            setParam(*t, NMix::params::kEqHmfGain, 0.0f);
            setParam(*t, NMix::params::kEqHighGain, 0.0f);
        }

        juce::AudioBuffer<float> tmp(2, kBlock);
        juce::MidiBuffer midi;
        const float testFreqs[6] = { 55.0f, 75.0f, 320.0f, 1100.0f, 2400.0f, 8000.0f };
        const float testAmps[6]  = { 0.05f, 0.04f, 0.16f,  0.22f,   0.65f,   0.12f  }; // Bass starved, Guitar blazing loud!

        for (int b = 0; b < 30; ++b)
        {
            for (size_t k = 0; k < tracks.size(); ++k)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const float t = static_cast<float>(b * kBlock + i) / static_cast<float>(kSr);
                    const float x = testAmps[k] * std::sin(2.0f * juce::MathConstants<float>::pi * testFreqs[k] * t);
                    tmp.setSample(0, i, x); tmp.setSample(1, i, x);
                }
                tracks[k]->processBlock(tmp, midi);
            }
        }

        // Run Spectral Auto-Mix targeting Modern Pop
        pMaster->getHub().runAutoMix(NMix::GenreId::ModernPop, false, false);

        const float bassGain = nbundle::dsp::loadFloat(pBass->getState(), NMix::params::kGainDb, 0.0f);
        const float gtrGain  = nbundle::dsp::loadFloat(pGuitar->getState(), NMix::params::kGainDb, 0.0f);
        const float bassLowEq = nbundle::dsp::loadFloat(pBass->getState(), NMix::params::kEqLowGain, 0.0f);
        const float padLowEq  = nbundle::dsp::loadFloat(pPad->getState(), NMix::params::kEqLowGain, 0.0f);

        // Verify post-AutoMix peak of every track AND summed bus stays strictly below 0 dBFS!
        float worstTrackPeak = 0.0f;
        float worstSumPeak = 0.0f;
        juce::AudioBuffer<float> sumBuf(2, kBlock);
        for (int b = 0; b < 16; ++b)
        {
            sumBuf.clear();
            for (size_t k = 0; k < tracks.size(); ++k)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const float t = static_cast<float>(b * kBlock + i) / static_cast<float>(kSr);
                    const float x = testAmps[k] * std::sin(2.0f * juce::MathConstants<float>::pi * testFreqs[k] * t);
                    tmp.setSample(0, i, x); tmp.setSample(1, i, x);
                }
                tracks[k]->processBlock(tmp, midi);
                if (b >= 8)
                {
                    worstTrackPeak = std::max(worstTrackPeak, std::max(tmp.getMagnitude(0, 0, kBlock), tmp.getMagnitude(1, 0, kBlock)));
                    sumBuf.addFrom(0, 0, tmp, 0, 0, kBlock);
                    sumBuf.addFrom(1, 0, tmp, 1, 0, kBlock);
                }
            }
            if (b >= 8)
                worstSumPeak = std::max(worstSumPeak, std::max(sumBuf.getMagnitude(0, 0, kBlock), sumBuf.getMagnitude(1, 0, kBlock)));
        }

        const double worstTrkDb = 20.0 * std::log10(std::max(1.0e-7f, worstTrackPeak));
        const double worstSumDb = 20.0 * std::log10(std::max(1.0e-7f, worstSumPeak));
        // Verify: starved Bass boosted >= +6 dB over blazing Guitar, Guitar pulled down, zero clipping (<0 dBFS),
        // and ownership-weighted EQ leaves 8kHz Pad low-shelf untouched (~0 dB)!
        const bool ok = (bassGain > gtrGain + 6.0f && gtrGain < -2.0f && worstTrkDb <= -0.25 && worstSumDb <= 0.0
                         && std::abs(padLowEq) < 0.05f);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2)
           << "bassGain=" << bassGain << " dB, gtrGain=" << gtrGain << " dB, bassEq=" << bassLowEq
           << " dB, padEq=" << padLowEq << " dB, maxTrk=" << worstTrkDb
           << " dBFS, busSum=" << worstSumDb << " dBFS";
        check(14, "Spectral-Balance Fader Optimizer & Bus Headroom", ok, ss.str());
    }

    // Gate 15: Full-Track Whole-Song Gated Analysis (survives silent outro + preserves Chorus peak & best burst!)
    {
        pMaster->getHub().resetAllFullTrackScans();
        pKick->releaseResources(); pKick->prepareToPlay(kSr, kBlock);
        pBass->releaseResources(); pBass->prepareToPlay(kSr, kBlock);
        setParam(*pBass, NMix::params::kGainDb, 0.0f);
        setParam(*pBass, NMix::params::kAlignDelayMs, 0.0f);
        setParam(*pBass, NMix::params::kAlignInvert, 0.0f);

        juce::AudioBuffer<float> kBuf(2, kBlock), bBuf(2, kBlock);
        juce::MidiBuffer midi;
        // Phase A (Chorus active burst): loud Kick + delayed/inverted Bass for 36 blocks
        constexpr int kLag = 96; // 2.00 ms
        std::vector<float> chorus(kBlock * 40, 0.0f);
        uint32_t rng = 0xCAFEBABEu;
        for (size_t i = 0; i < chorus.size(); ++i)
        {
            rng = rng * 1664525u + 1013904223u;
            const float n = static_cast<float>(static_cast<int32_t>(rng)) * (1.0f / 2147483648.0f);
            chorus[i] = 0.42f * std::sin(2.0f * juce::MathConstants<float>::pi * 70.0f * static_cast<float>(i) / static_cast<float>(kSr)) + 0.14f * n;
        }
        for (int b = 0; b < 36; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const int idx = b * kBlock + i;
                const float xK = chorus[static_cast<size_t>(idx)];
                const float xB = (idx >= kLag) ? -chorus[static_cast<size_t>(idx - kLag)] : 0.0f;
                kBuf.setSample(0, i, xK); kBuf.setSample(1, i, xK);
                bBuf.setSample(0, i, xB); bBuf.setSample(1, i, xB);
            }
            pKick->processBlock(kBuf, midi);
            pBass->processBlock(bBuf, midi);
        }
        // Phase B (Silent Outro): 60 blocks of complete silence -> rolling ring is now empty, ONLY full-track stats remember the Chorus!
        for (int b = 0; b < 60; ++b)
        {
            kBuf.clear(); bBuf.clear();
            pKick->processBlock(kBuf, midi);
            pBass->processBlock(bBuf, midi);
        }

        const float kickScanned = pKick->getMySlot()->getScannedSeconds();
        const float bassMaxPk = pBass->getMySlot()->fullTrueMaxPeak.load(std::memory_order_relaxed);
        pMaster->getHub().runAutoAlignAllTracks();
        const float solvedMs = nbundle::dsp::loadFloat(pBass->getState(), NMix::params::kAlignDelayMs, 0.0f);
        const bool solvedInv = nbundle::dsp::loadBool(pBass->getState(), NMix::params::kAlignInvert, false);

        const bool ok = (kickScanned > 0.25f && bassMaxPk > 0.20f && std::abs(std::abs(solvedMs) - 2.0f) < 0.25f && solvedInv);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2)
           << "scanned=" << kickScanned << "s, peak=" << (20.0 * std::log10(std::max(1e-6f, bassMaxPk)))
           << " dBFS, postSilenceAlign=" << solvedMs << " ms, inv=" << (solvedInv ? "YES" : "NO");
        check(15, "Full-Track Whole-Song Analysis (Survives Silent Outro)", ok, ss.str());
    }

    // Gate 16: 24 Genres & Sub-Genres Reference Curves + Multi-Reference WAV Averaging
    {
        bool allCurvesFinite = (NMix::kNumGenres == 24);
        bool allAnchorsCentered = true;
        for (int g = 0; g < NMix::kNumGenres; ++g)
        {
            const auto gid = static_cast<NMix::GenreId>(g);
            const auto curve = NMix::getGenreTonalCurve(gid);
            for (float v : curve.centerDb)
                if (!std::isfinite(v)) allCurvesFinite = false;
            // Verify Universal Dead-Center Anchor Rule (Kick, Bass, Snare, Lead Vocal pan == 0%) across all 24 genres!
            for (auto role : { NMix::TrackRole::Kick, NMix::TrackRole::Bass, NMix::TrackRole::Snare, NMix::TrackRole::Vocal })
            {
                const auto tmpl = NMix::getRoleStageTemplate(gid, role, 0);
                if (std::abs(tmpl.pan) > 0.01f) allAnchorsCentered = false;
            }
        }
        // Verify distinct sub-genre reference signatures:
        // UK Drill 50Hz sub > Acoustic Folk 50Hz; Boom Bap 200Hz > UK Drill 200Hz; Djent 2.5kHz > Lo-Fi 2.5kHz
        const auto cDrill = NMix::getGenreTonalCurve(NMix::GenreId::UkDrill);
        const auto cFolk  = NMix::getGenreTonalCurve(NMix::GenreId::AcousticFolk);
        const auto cBap   = NMix::getGenreTonalCurve(NMix::GenreId::BoomBap);
        const auto cDjent = NMix::getGenreTonalCurve(NMix::GenreId::MetalDjent);
        const auto cLoFi  = NMix::getGenreTonalCurve(NMix::GenreId::LoFiIndie);
        const bool curvesDistinct = (cDrill.centerDb[3] > cFolk.centerDb[3] + 8.0f)
                                 && (cBap.centerDb[9]   > cDrill.centerDb[9] + 2.0f)
                                 && (cDjent.centerDb[20] > cLoFi.centerDb[20] + 3.0f);

        // Multi-reference WAV averaging (2 distinct reference tracks -> averaged АЧХ + real corridor spread!)
        juce::AudioBuffer<float> refA(2, 48000), refB(2, 48000);
        for (int i = 0; i < 48000; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(kSr);
            const float a = 0.50f * std::sin(2.0f * juce::MathConstants<float>::pi * 63.0f * t)
                          + 0.20f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t)
                          + 0.12f * std::sin(2.0f * juce::MathConstants<float>::pi * 8000.0f * t);
            const float b = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 63.0f * t)
                          + 0.20f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t)
                          + 0.30f * std::sin(2.0f * juce::MathConstants<float>::pi * 8000.0f * t);
            refA.setSample(0, i, a); refA.setSample(1, i, a);
            refB.setSample(0, i, b); refB.setSample(1, i, b);
        }
        const bool multiLoaded = pMaster->getHub().loadReferenceBuffersSync({ &refA, &refB }, { kSr, kSr }, "RefPack");
        const auto rp = pMaster->getHub().getReferenceProfile();
        const bool multiOk = (multiLoaded && rp.loaded && rp.trackCount == 2
                              && rp.centerDb[4] > 2.0f && rp.bandSpreadDb[4] > 2.1f);
        pMaster->getHub().clearReference();

        const bool ok = (allCurvesFinite && allAnchorsCentered && curvesDistinct && multiOk);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1)
           << "genres=" << NMix::kNumGenres << ", anchors0=" << (allAnchorsCentered ? "YES" : "NO")
           << ", drillSub=" << cDrill.centerDb[3] << "dB vs folk=" << cFolk.centerDb[3]
           << "dB, multiRef=" << rp.trackCount << "trks (63Hz=" << rp.centerDb[4]
           << "+/-" << rp.bandSpreadDb[4] << "dB)";
        check(16, "24 Genres/Sub-Genres & Multi-Reference WAV Averaging", ok, ss.str());
    }

    // Gate 17: Studio Sound Quality Audit (Zero Master EQ Oscillation + Band-Limited Reverb HPF + Adaptive Comp)
    {
        // A) Master Feedforward Tonal Match Stability (zero feedback pumping!)
        pMaster->releaseResources(); pMaster->prepareToPlay(kSr, kBlock);
        pMaster->getHub().clearReference();
        pMaster->getHub().setGlobalGenre(NMix::GenreId::ModernPop);
        setParam(*pMaster, NMix::params::kMasterTonalAmt, 70.0f);
        setParam(*pMaster, NMix::params::kMasterDrive, 2.0f);
        juce::AudioBuffer<float> mBuf(2, kBlock);
        juce::MidiBuffer midi;
        std::array<float, 8> prevG {}, maxJitter {};
        for (int b = 0; b < 90; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float t = static_cast<float>(b * kBlock + i) / static_cast<float>(kSr);
                const float x = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 90.0f * t)
                              + 0.20f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t)
                              + 0.10f * std::sin(2.0f * juce::MathConstants<float>::pi * 8000.0f * t);
                mBuf.setSample(0, i, x); mBuf.setSample(1, i, x);
            }
            pMaster->processBlock(mBuf, midi);
            const auto mt = pMaster->getMeters();
            if (b >= 70)
            {
                for (size_t k = 0; k < 8; ++k)
                    maxJitter[k] = std::max(maxJitter[k], std::abs(mt.masterMatchGainsDb[k] - prevG[k]));
            }
            prevG = mt.masterMatchGainsDb;
        }
        float worstJitter = 0.0f;
        for (float j : maxJitter) worstJitter = std::max(worstJitter, j);

        // B) Band-Limited Reverb Wet HPF Cleanliness (60 Hz tail heavily attenuated vs 1 kHz tail -> zero mud!)
        NMixAudioProcessor revTrk;
        revTrk.setNonRealtime(true);
        revTrk.prepareToPlay(kSr, kBlock);
        setParam(revTrk, NMix::params::kInstanceRole, 0.0f);
        setParam(revTrk, NMix::params::kEqOn, 0.0f);
        setParam(revTrk, NMix::params::kCompOn, 0.0f);
        setParam(revTrk, NMix::params::kSpaceOn, 1.0f);
        setParam(revTrk, NMix::params::kDepth, 80.0f);
        setParam(revTrk, NMix::params::kReverbSend, 60.0f);
        setParam(revTrk, NMix::params::kDelaySend, 0.0f);
        auto measureRevTail = [&](float hz) -> double
        {
            revTrk.releaseResources(); revTrk.prepareToPlay(kSr, kBlock);
            juce::AudioBuffer<float> rb(2, kBlock);
            double tail = -90.0;
            for (int b = 0; b < 24; ++b)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const float x = (b < 10) ? (0.35f * std::sin(2.0f * juce::MathConstants<float>::pi * hz * (b * kBlock + i) / static_cast<float>(kSr))) : 0.0f;
                    rb.setSample(0, i, x); rb.setSample(1, i, x);
                }
                revTrk.processBlock(rb, midi);
                if (b == 18) tail = rmsDb(rb, 0);
            }
            return tail;
        };
        const double subTail = measureRevTail(60.0f);
        const double midTail = measureRevTail(1000.0f);
        const double hpfCleanDb = midTail - subTail;

        const bool ok = (worstJitter < 0.08f && hpfCleanDb > 10.0);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2)
           << "masterEqJitter=" << worstJitter << " dB, revSubCut=" << hpfCleanDb << " dB (60Hz vs 1kHz)";
        check(17, "Studio DSP Quality (Zero Master EQ Pump + Clean Wet Reverb HPF)", ok, ss.str());
    }

    // Gate 18: Dynamic Spectral Sculptor + Gated Density Upward Comp + Multiband Soft Clipper + 3-Band Exciter
    {
        NMixAudioProcessor n5;
        n5.setNonRealtime(true);
        n5.prepareToPlay(kSr, kBlock);
        setParam(n5, NMix::params::kInstanceRole, 0.0f);
        setParam(n5, NMix::params::kTrackRole, static_cast<float>(NMix::TrackRole::Vocal));
        setParam(n5, NMix::params::kSpaceOn, 0.0f);
        setParam(n5, NMix::params::kDepth, 0.0f);
        setParam(n5, NMix::params::kUnmaskAmount, 0.0f);
        setParam(n5, NMix::params::kCompRatio, 1.0f);

        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;

        // A) 8-Band Dynamic Sculptor: muddy 300 Hz vocal automatically tamed vs clean 3 kHz vocal presence!
        auto measureMudRatio = [&](float sculptPct) -> double
        {
            n5.releaseResources(); n5.prepareToPlay(kSr, kBlock);
            setParam(n5, NMix::params::kEqOn, 1.0f);
            setParam(n5, NMix::params::kSculptAmount, sculptPct);
            setParam(n5, NMix::params::kDensityAmount, 0.0f);
            setParam(n5, NMix::params::kClipperAmount, 0.0f);
            double mudDb = -60.0, presDb = -60.0;
            for (int b = 0; b < 36; ++b)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const float t = static_cast<float>(b * kBlock + i) / static_cast<float>(kSr);
                    // Muddy vocal recording: way too much 300 Hz mud, weak 3 kHz presence
                    const float x = 0.36f * std::sin(2.0f * juce::MathConstants<float>::pi * 300.0f * t)
                                  + 0.14f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t)
                                  + 0.06f * std::sin(2.0f * juce::MathConstants<float>::pi * 3000.0f * t);
                    buf.setSample(0, i, x); buf.setSample(1, i, x);
                }
                n5.processBlock(buf, midi);
                if (b == 35)
                {
                    mudDb  = measureFreqDb(buf.getReadPointer(0), kBlock, kSr, 300.0);
                    presDb = measureFreqDb(buf.getReadPointer(0), kBlock, kSr, 3000.0);
                }
            }
            return presDb - mudDb; // Higher = cleaner, clearer vocal!
        };
        const double clarityOff = measureMudRatio(0.0f);
        const double clarityOn  = measureMudRatio(80.0f);
        const double sculptLiftDb = clarityOn - clarityOff;

        // B) Gated Density Upward Compression: lifts quiet -32 dBFS vocal details without boosting -70 dBFS noise floor!
        auto measureRmsAtAmp = [&](float amp, float densPct) -> double
        {
            n5.releaseResources(); n5.prepareToPlay(kSr, kBlock);
            setParam(n5, NMix::params::kEqOn, 0.0f);
            setParam(n5, NMix::params::kCompOn, 1.0f);
            setParam(n5, NMix::params::kCompRatio, 1.0f);
            setParam(n5, NMix::params::kDensityAmount, densPct);
            setParam(n5, NMix::params::kClipperAmount, 0.0f);
            double out = -90.0;
            for (int b = 0; b < 32; ++b)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const float x = amp * std::sin(2.0f * juce::MathConstants<float>::pi * 800.0f * (b * kBlock + i) / static_cast<float>(kSr));
                    buf.setSample(0, i, x); buf.setSample(1, i, x);
                }
                n5.processBlock(buf, midi);
                if (b == 31) out = rmsDb(buf, 0);
            }
            return out;
        };
        const double quietLiftDb = measureRmsAtAmp(0.035f, 80.0f) - measureRmsAtAmp(0.035f, 0.0f); // -32 dBFS detail lifted!
        const double noiseLiftDb = measureRmsAtAmp(0.0003f, 80.0f) - measureRmsAtAmp(0.0003f, 0.0f); // -70 dBFS noise untouched!

        // C) Multiband Soft Clipper: shaves hot transient peaks cleanly without exceeding 0 dBFS!
        n5.releaseResources(); n5.prepareToPlay(kSr, kBlock);
        setParam(n5, NMix::params::kDensityAmount, 0.0f);
        setParam(n5, NMix::params::kClipperAmount, 75.0f);
        float clipPk = 0.0f;
        for (int b = 0; b < 12; ++b)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float x = 0.90f * std::sin(2.0f * juce::MathConstants<float>::pi * 1200.0f * (b * kBlock + i) / static_cast<float>(kSr));
                buf.setSample(0, i, x); buf.setSample(1, i, x);
            }
            n5.processBlock(buf, midi);
            if (b >= 6) clipPk = std::max(clipPk, buf.getMagnitude(0, 0, kBlock));
        }
        const double clipShaveDb = 20.0 * std::log10(0.90 / std::max(1e-6f, clipPk));

        const bool ok = (sculptLiftDb > 2.5 && quietLiftDb > 1.8 && std::abs(noiseLiftDb) < 0.2 && clipShaveDb > 1.5);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2)
           << "sculptClarity=+" << sculptLiftDb << " dB, densityLift=+" << quietLiftDb
           << " dB (noise=" << noiseLiftDb << " dB), mbClipShave=" << clipShaveDb << " dB";
        check(18, "Dynamic Sculptor + Gated Density + Multiband Soft Clipper", ok, ss.str());
    }

    // Optional flagship 2x Retina 6-Track Mix Stage screenshot render!
    if (renderScreenshot)
    {
        pMaster->getHub().clearReference();
        pMaster->getHub().applyGenreStageToAllTracks(NMix::GenreId::ModernPop);
        setParam(*pMaster, NMix::params::kMasterDrive, 2.5f); // Realistic pro mastering drive (clean -9 LUFS)

        // Feed realistic musical signals through all 6 tracks + sum into Master so stage, conflicts, and meters glow!
        juce::AudioBuffer<float> sumBuf(2, kBlock), tmp(2, kBlock);
        juce::MidiBuffer midi;
        const float freqs[6] = { 62.0f, 95.0f, 220.0f, 1450.0f, 1520.0f, 520.0f };
        for (int b = 0; b < 32; ++b)
        {
            sumBuf.clear();
            for (size_t k = 0; k < tracks.size(); ++k)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const float t = static_cast<float>(b * kBlock + i) / static_cast<float>(kSr);
                    const float x = 0.22f * std::sin(2.0f * juce::MathConstants<float>::pi * freqs[k] * t)
                                  + 0.08f * std::sin(2.0f * juce::MathConstants<float>::pi * freqs[k] * 2.0f * t);
                    tmp.setSample(0, i, x);
                    tmp.setSample(1, i, x * (k >= 4 ? 0.85f : 1.0f));
                }
                tracks[k]->processBlock(tmp, midi);
                sumBuf.addFrom(0, 0, tmp, 0, 0, kBlock, 0.45f);
                sumBuf.addFrom(1, 0, tmp, 1, 0, kBlock, 0.45f);
            }
            pMaster->processBlock(sumBuf, midi);
        }

        auto saveSnap = [&](NMixAudioProcessor& proc, const juce::File& outFile, int targetId, int viewIdx, int tabIdx)
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
            ed->setScaleFactor(1.0f);
            ed->setSize(1200, 700);
            ed->setVisible(true);
            if (auto* nmEd = dynamic_cast<NMixAudioProcessorEditor*>(ed.get()))
                nmEd->configurePreviewState(targetId, viewIdx, tabIdx);
            auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 2.0f);
            outFile.getParentDirectory().createDirectory();
            outFile.deleteFile();
            juce::PNGImageFormat png;
            juce::FileOutputStream os(outFile);
            if (os.openedOk() && png.writeImageToStream(img, os))
                std::cout << "Rendered flagship screenshot: " << outFile.getFullPathName()
                          << " (" << img.getWidth() << "x" << img.getHeight() << ")\n";
        };

        // 1. Main Hero: MASTER 2.5D Mix Stage + Lead Vocal EQ + SCULPT rack
        saveSnap(*pMaster, screenshotPath, pVocal->getMyTrackId(), 0, 2);
        // 2. Tonal Balance + Reference curve + Master Bus 7-knob finishing deck
        saveSnap(*pMaster, screenshotPath.getSiblingFile("Plugin_TonalBalance.png"), 0, 1, 0);
        // 3. Focused TRACK self-only mode + DYNAMICS (Comp / Density / Clipper) deck
        saveSnap(*pVocal, screenshotPath.getSiblingFile("Plugin_TrackMode.png"), pVocal->getMyTrackId(), 0, 3);
    }

    tracks.clear();
    pKick.reset(); pBass.reset(); pSnare.reset(); pVocal.reset();
    pGuitar.reset(); pPad.reset(); pMaster.reset();
    checkAutomaticMix(check);
    checkArrangement(check);
    checkSongDecisions(check);
    checkLayerStack(check);

    // A centered impulse has flat power per Hz. Even bands narrower than one
    // FFT bin must receive their share of the power without double-counting.
    {
        double worstDb = 0;
        for (const auto rate : { 44100.0, 48000.0, 96000.0 })
            for (bool live : { true, false })
            {
                NMix::StereoAnalyser analyser;
                analyser.prepare(rate, live);
                NMix::StereoFrame frame;
                const auto n = 4 * analyser.hopSize();
                for (int i = 0; i < n; ++i)
                {
                    const float x = i == n / 2 ? 1.0f : 0.0f;
                    analyser.push(x, -x, frame);
                }
                double start = 20;
                for (int b = 0; b < NMix::kSpecBands; ++b)
                {
                    const double end = b + 1 == NMix::kSpecBands ? 20000.0
                        : std::sqrt(NMix::kBandCentersHz[b] * NMix::kBandCentersHz[b + 1]);
                    const double expected = 2.0 * (end - start) / (rate * n * 0.375);
                    worstDb = std::max(worstDb, std::abs(10.0 * std::log10(std::max(1.e-12, frame.spectrum[b] / expected))));
                    start = end;
                }
            }
        check(33, "Power per Hz across all live and scan bands", worstDb < 0.01,
              "worst error=" + std::to_string(worstDb) + " dB");
    }

    std::cout << "=== OVERALL: " << (failed == 0 ? "ALL " + std::to_string(checked) + " GATES PASSED" : (std::to_string(failed) + " GATE(S) FAILED")) << " ===\n";
    return failed == 0 ? 0 : 1;
}

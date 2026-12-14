#include "NConvProcessor.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace NConv
{
namespace
{
inline float peakToDb(float peak) noexcept
{
    return static_cast<float>(nbundle::dsp::linToDb(std::max(1.0e-4, static_cast<double>(peak))));
}

inline float hermite4f(float ym1, float y0, float y1, float y2, float t) noexcept
{
    const float c0 = y0;
    const float c1 = 0.5f * (y1 - ym1);
    const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

inline double hermite4d(double ym1, double y0, double y1, double y2, double t) noexcept
{
    const double c0 = y0;
    const double c1 = 0.5 * (y1 - ym1);
    const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
    const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

inline double readDelayHermite(const std::vector<float>& buf, int bufSize, int writePos, double delaySamps) noexcept
{
    double rp = static_cast<double>(writePos) - delaySamps;
    while (rp < 0.0)
        rp += static_cast<double>(bufSize);
    while (rp >= static_cast<double>(bufSize))
        rp -= static_cast<double>(bufSize);

    const int i0 = static_cast<int>(std::floor(rp)) % bufSize;
    const double frac = rp - std::floor(rp);
    const int im1 = (i0 - 1 + bufSize) % bufSize;
    const int i1  = (i0 + 1) % bufSize;
    const int i2  = (i0 + 2) % bufSize;

    return hermite4d(static_cast<double>(buf[static_cast<size_t>(im1)]),
                     static_cast<double>(buf[static_cast<size_t>(i0)]),
                     static_cast<double>(buf[static_cast<size_t>(i1)]),
                     static_cast<double>(buf[static_cast<size_t>(i2)]),
                     frac);
}

inline juce::AudioBuffer<float> promoteToFourChannels(const juce::AudioBuffer<float>& src)
{
    const int n = src.getNumSamples();
    if (src.getNumChannels() >= 4)
    {
        juce::AudioBuffer<float> out(4, n);
        for (int ch = 0; ch < 4; ++ch)
            out.copyFrom(ch, 0, src, ch, 0, n);
        return out;
    }

    // Dual-mono stereo (L, R) -> True Stereo (LL=L, LR=0, RL=0, RR=R)
    juce::AudioBuffer<float> out(4, n);
    out.clear();
    out.copyFrom(0, 0, src, 0, 0, n);
    out.copyFrom(3, 0, src, src.getNumChannels() > 1 ? 1 : 0, 0, n);
    return out;
}
} // namespace

void Processor::IrWorkerThread::run()
{
    while (!threadShouldExit())
    {
        owner.irWakeEvent.wait(50);
        if (threadShouldExit())
            break;

        while (!threadShouldExit() && owner.irDirty.exchange(false, std::memory_order_acq_rel))
        {
            const int    bank     = owner.reqIrBank.load(std::memory_order_relaxed);
            const int    bankB    = owner.reqIrBankB.load(std::memory_order_relaxed);
            const float  blend    = owner.reqIrBlend.load(std::memory_order_relaxed);
            const float  startPct = owner.reqIrStart.load(std::memory_order_relaxed);
            const float  trimPct  = owner.reqIrTrim.load(std::memory_order_relaxed);
            const float  attackMs = owner.reqIrAttack.load(std::memory_order_relaxed);
            const float  stretch  = owner.reqIrStretch.load(std::memory_order_relaxed);
            const float  decay    = owner.reqDecay.load(std::memory_order_relaxed);
            const bool   rev      = owner.reqReverse.load(std::memory_order_relaxed);
            const double targetSr = owner.reqSampleRate.load(std::memory_order_relaxed);

            owner.rebuildAndLoadIr(bank, bankB, blend, startPct, trimPct, attackMs,
                                   stretch, decay, rev, targetSr);
        }
    }
}

Processor::Processor()
    : workerThread(*this)
{
    workerThread.startThread(juce::Thread::Priority::normal);
}

Processor::~Processor()
{
    workerThread.signalThreadShouldExit();
    irWakeEvent.signal();
    workerThread.stopThread(2000);
}

void Processor::prepare(double sampleRate, int maxBlockSize)
{
    sr = std::max(8000.0, sampleRate);
    maxBlock = std::max(16, maxBlockSize);
    reqSampleRate.store(sr, std::memory_order_relaxed);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sr;
    spec.maximumBlockSize = static_cast<juce::uint32>(maxBlock);
    spec.numChannels = 2;

    convL.prepare(spec);
    convR.prepare(spec);

    // Up to 1.05s pre-delay to support tempo-synced divisions (e.g. 1/4 at 60 BPM = 1000 ms)
    preDelayMaxSamples = static_cast<int>(std::ceil(sr * 1.05)) + 64;
    preDelayBufL.assign(static_cast<size_t>(preDelayMaxSamples), 0.0f);
    preDelayBufR.assign(static_cast<size_t>(preDelayMaxSamples), 0.0f);
    preDelayWritePos = 0;

    modMaxSamples = static_cast<int>(std::ceil(sr * 0.05)) + 64;
    modBufL.assign(static_cast<size_t>(modMaxSamples), 0.0f);
    modBufR.assign(static_cast<size_t>(modMaxSamples), 0.0f);
    modWritePos = 0;
    modPhaseL = 0.0;
    modPhaseR = 0.25;

    duckEnv = 0.0;
    duckAttCoeff = std::exp(-1.0 / (0.008 * sr));
    duckRelCoeff = std::exp(-1.0 / (0.220 * sr));

    dryBuffer.setSize(2, maxBlock, false, true, true);
    wetBuffer.setSize(2, maxBlock, false, true, true);
    tsBufL.setSize(2, maxBlock, false, true, true);
    tsBufR.setSize(2, maxBlock, false, true, true);

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto idx = static_cast<size_t>(ch);
        hpfFilter[idx].reset();
        eqLowFilter[idx].reset();
        eqMidFilter[idx].reset();
        eqHighFilter[idx].reset();
        lpfFilter[idx].reset();
        dcBlocker[idx].prepare(sr, 5.0);
    }

    smoothMix.reset(sr, 0.015);
    smoothWidth.reset(sr, 0.015);
    smoothOutGain.reset(sr, 0.015);
    smoothPreDelaySamp.reset(sr, 0.025);
    smoothTailMod.reset(sr, 0.020);
    smoothDuck.reset(sr, 0.020);
    smoothAutoNormGain.reset(sr, 0.025);

    lastIrBank = -1;
    lastIrBankB = -1;
    forceRebuild.store(true, std::memory_order_release);
    irDirty.store(true, std::memory_order_release);
    irWakeEvent.signal();
}

void Processor::reset()
{
    convL.reset();
    convR.reset();
    std::fill(preDelayBufL.begin(), preDelayBufL.end(), 0.0f);
    std::fill(preDelayBufR.begin(), preDelayBufR.end(), 0.0f);
    preDelayWritePos = 0;

    std::fill(modBufL.begin(), modBufL.end(), 0.0f);
    std::fill(modBufR.begin(), modBufR.end(), 0.0f);
    modWritePos = 0;
    modPhaseL = 0.0;
    modPhaseR = 0.25;
    duckEnv = 0.0;

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto idx = static_cast<size_t>(ch);
        hpfFilter[idx].reset();
        eqLowFilter[idx].reset();
        eqMidFilter[idx].reset();
        eqHighFilter[idx].reset();
        lpfFilter[idx].reset();
        dcBlocker[idx].reset();
    }

    meterInL.store(-60.0f, std::memory_order_relaxed);
    meterInR.store(-60.0f, std::memory_order_relaxed);
    meterOutL.store(-60.0f, std::memory_order_relaxed);
    meterOutR.store(-60.0f, std::memory_order_relaxed);
    meterWetL.store(-60.0f, std::memory_order_relaxed);
    meterWetR.store(-60.0f, std::memory_order_relaxed);
    meterDuckGrDb.store(0.0f, std::memory_order_relaxed);
}

bool Processor::loadCustomIrFromFile(const juce::File& file, juce::String& errorOut, bool slotB)
{
    if (!file.existsAsFile())
    {
        errorOut = "IR file does not exist.";
        return false;
    }

    juce::AudioFormatManager mgr;
    mgr.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(mgr.createReaderFor(file));
    if (!reader)
    {
        errorOut = "Unsupported audio format (use .wav or .aiff).";
        return false;
    }

    const int numSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples,
                                                                 static_cast<juce::int64>(reader->sampleRate * 12.0)));
    if (numSamples <= 4)
    {
        errorOut = "IR file is empty.";
        return false;
    }

    const int fileCh = static_cast<int>(reader->numChannels);
    juce::AudioBuffer<float> loaded(std::max(1, fileCh), numSamples);
    if (!reader->read(&loaded, 0, numSamples, 0, true, true))
    {
        errorOut = "Failed to read IR audio samples.";
        return false;
    }

    // Preserve 4-channel True Stereo (LL, LR, RL, RR) or ensure stereo (2-ch)
    juce::AudioBuffer<float> formatted;
    if (fileCh >= 4)
    {
        formatted.setSize(4, numSamples);
        for (int ch = 0; ch < 4; ++ch)
            formatted.copyFrom(ch, 0, loaded, ch, 0, numSamples);
    }
    else
    {
        formatted.setSize(2, numSamples);
        formatted.copyFrom(0, 0, loaded, 0, 0, numSamples);
        formatted.copyFrom(1, 0, loaded, fileCh > 1 ? 1 : 0, 0, numSamples);
    }

    // Scan sibling .wav / .aiff / .aif files in the same folder (sorted naturally)
    std::vector<juce::File> siblings;
    int foundIdx = -1;
    const auto parentDir = file.getParentDirectory();
    if (parentDir.isDirectory())
    {
        auto allFiles = parentDir.findChildFiles(juce::File::findFiles, false, "*.wav;*.aiff;*.aif;*.WAV;*.AIFF;*.AIF");
        siblings.reserve(static_cast<size_t>(allFiles.size()));
        for (const auto& f : allFiles)
            siblings.push_back(f);

        std::sort(siblings.begin(), siblings.end(),
                  [](const juce::File& a, const juce::File& b)
                  {
                      return a.getFileName().compareNatural(b.getFileName()) < 0;
                  });
        siblings.erase(std::unique(siblings.begin(), siblings.end()), siblings.end());

        for (int i = 0; i < static_cast<int>(siblings.size()); ++i)
        {
            if (siblings[static_cast<size_t>(i)] == file)
            {
                foundIdx = i;
                break;
            }
        }
    }

    {
        const juce::ScopedLock sl(customIrLock);
        auto& slot = slotB ? customSlotB : customSlotA;
        slot.rawIr = std::move(formatted);
        slot.sampleRate = std::max(8000.0, reader->sampleRate);
        slot.path = file.getFullPathName();
        slot.displayName = file.getFileNameWithoutExtension();
        slot.folderFiles = std::move(siblings);
        slot.folderIndex = foundIdx;
    }

    if (slotB)
    {
        customIrBActive.store(true, std::memory_order_release);
        customIrBSerial.fetch_add(1, std::memory_order_release);
    }
    else
    {
        customIrActive.store(true, std::memory_order_release);
        customIrSerial.fetch_add(1, std::memory_order_release);
    }

    requestIrRebuild();
    return true;
}

bool Processor::loadCustomIrBuffer(const juce::AudioBuffer<float>& irBuffer, double irSampleRate,
                                   const juce::String& displayName, bool slotB)
{
    const int numSamples = irBuffer.getNumSamples();
    const int inCh = irBuffer.getNumChannels();
    if (numSamples <= 4 || inCh <= 0)
        return false;

    juce::AudioBuffer<float> formatted;
    if (inCh >= 4)
    {
        formatted.setSize(4, numSamples);
        for (int ch = 0; ch < 4; ++ch)
            formatted.copyFrom(ch, 0, irBuffer, ch, 0, numSamples);
    }
    else
    {
        formatted.setSize(2, numSamples);
        formatted.copyFrom(0, 0, irBuffer, 0, 0, numSamples);
        formatted.copyFrom(1, 0, irBuffer, inCh > 1 ? 1 : 0, 0, numSamples);
    }

    {
        const juce::ScopedLock sl(customIrLock);
        auto& slot = slotB ? customSlotB : customSlotA;
        slot.rawIr = std::move(formatted);
        slot.sampleRate = std::max(8000.0, irSampleRate);
        slot.path.clear();
        slot.displayName = displayName.isNotEmpty() ? displayName : (slotB ? "Custom IR B" : "Custom IR A");
        slot.folderFiles.clear();
        slot.folderIndex = -1;
    }

    if (slotB)
    {
        customIrBActive.store(true, std::memory_order_release);
        customIrBSerial.fetch_add(1, std::memory_order_release);
    }
    else
    {
        customIrActive.store(true, std::memory_order_release);
        customIrSerial.fetch_add(1, std::memory_order_release);
    }

    requestIrRebuild();
    return true;
}

bool Processor::stepCustomIrFolder(int delta, juce::String& errorOut, bool slotB)
{
    juce::File nextFile;
    {
        const juce::ScopedLock sl(customIrLock);
        const auto& slot = slotB ? customSlotB : customSlotA;
        const int count = static_cast<int>(slot.folderFiles.size());
        if (count <= 1)
            return false;
        const int cur = std::clamp(slot.folderIndex, 0, count - 1);
        const int nextIdx = ((cur + delta) % count + count) % count;
        nextFile = slot.folderFiles[static_cast<size_t>(nextIdx)];
    }
    return loadCustomIrFromFile(nextFile, errorOut, slotB);
}

int Processor::getCustomIrFolderCount(bool slotB) const
{
    const juce::ScopedLock sl(customIrLock);
    return static_cast<int>((slotB ? customSlotB : customSlotA).folderFiles.size());
}

int Processor::getCustomIrFolderIndex(bool slotB) const
{
    const juce::ScopedLock sl(customIrLock);
    return (slotB ? customSlotB : customSlotA).folderIndex;
}

void Processor::clearCustomIr(bool slotB)
{
    if (slotB)
        customIrBActive.store(false, std::memory_order_release);
    else
        customIrActive.store(false, std::memory_order_release);

    requestIrRebuild();
}

juce::String Processor::getCustomIrPath(bool slotB) const
{
    const juce::ScopedLock sl(customIrLock);
    return slotB ? customSlotB.path : customSlotA.path;
}

juce::String Processor::getCustomIrName(bool slotB) const
{
    const juce::ScopedLock sl(customIrLock);
    const auto& slot = slotB ? customSlotB : customSlotA;
    if (slot.displayName.isNotEmpty())
        return slot.displayName;
    if (slot.path.isNotEmpty())
        return juce::File(slot.path).getFileNameWithoutExtension();
    return {};
}

juce::AudioBuffer<float> Processor::resampleBufferHermite(const juce::AudioBuffer<float>& src,
                                                          double srcSr, double dstSr)
{
    const int srcLen = src.getNumSamples();
    const int numCh = src.getNumChannels();
    if (srcLen <= 4 || std::abs(srcSr - dstSr) < 1.0)
    {
        juce::AudioBuffer<float> copy;
        copy.makeCopyOf(src);
        return copy;
    }

    const double ratio = dstSr / std::max(8000.0, srcSr);
    const int dstLen = std::clamp(static_cast<int>(std::round(srcLen * ratio)),
                                  32,
                                  static_cast<int>(dstSr * 16.0));
    juce::AudioBuffer<float> out(numCh, dstLen);

    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* s = src.getReadPointer(ch);
        float* d = out.getWritePointer(ch);
        for (int i = 0; i < dstLen; ++i)
        {
            const double pos = static_cast<double>(i) / ratio;
            const int i0 = std::clamp(static_cast<int>(std::floor(pos)), 0, srcLen - 1);
            const int im1 = std::max(0, i0 - 1);
            const int i1  = std::min(srcLen - 1, i0 + 1);
            const int i2  = std::min(srcLen - 1, i0 + 2);
            const float frac = static_cast<float>(pos - i0);
            d[i] = hermite4f(s[im1], s[i0], s[i1], s[i2], frac);
        }
    }
    return out;
}

juce::AudioBuffer<float> Processor::generateBuiltInIr(int irBank, double sampleRate)
{
    const double fs = std::max(8000.0, sampleRate);

    // Duration in seconds per IR mode
    double durSec = 1.6;
    switch (irBank)
    {
        case 0: durSec = 0.65; break;  // Studio Room
        case 1: durSec = 2.40; break;  // Concert Hall
        case 2: durSec = 1.80; break;  // EMT Plate
        case 3: durSec = 1.35; break;  // Spring Tank
        case 4: durSec = 0.055; break; // 4x12 V30 Cab
        case 5: durSec = 0.048; break; // 1x12 Tweed Cab
        case 6: durSec = 0.065; break; // Bass 8x10 Cab
        case 7: durSec = 1.60; break;  // Reverse Swell
        default: durSec = 1.50; break;
    }

    const int n = std::max(64, static_cast<int>(std::round(durSec * fs)));
    juce::AudioBuffer<float> ir(2, n);
    ir.clear();

    auto* L = ir.getWritePointer(0);
    auto* R = ir.getWritePointer(1);

    std::mt19937 rngL(static_cast<uint32_t>(104729 + irBank * 7919));
    std::mt19937 rngR(static_cast<uint32_t>(314159 + irBank * 6271));
    std::uniform_real_distribution<double> uni(-1.0, 1.0);

    if (irBank <= 3 || irBank == 7)
    {
        // Reverb & Spatial IRs (Room, Hall, Plate, Spring, Reverse Swell)
        nbundle::dsp::Biquad64 lpL, lpR, hpL, hpR;
        double lpFreq = 9000.0;
        double hpFreq = 90.0;
        double decayRate = 4.2;

        if (irBank == 0)      { lpFreq = 8500.0;  hpFreq = 110.0; decayRate = 8.5; } // Studio Room
        else if (irBank == 1) { lpFreq = 7200.0;  hpFreq = 75.0;  decayRate = 2.8; } // Concert Hall
        else if (irBank == 2) { lpFreq = 12500.0; hpFreq = 130.0; decayRate = 3.6; } // EMT Plate
        else if (irBank == 3) { lpFreq = 5200.0;  hpFreq = 180.0; decayRate = 4.4; } // Spring Tank
        else                  { lpFreq = 9500.0;  hpFreq = 120.0; decayRate = 3.2; } // Reverse Swell

        lpL.setLowpass(fs, lpFreq, 0.707);
        lpR.setLowpass(fs, lpFreq, 0.707);
        hpL.setHighpass(fs, hpFreq, 0.707);
        hpR.setHighpass(fs, hpFreq, 0.707);

        // Early reflections for Room & Hall
        if (irBank == 0 || irBank == 1)
        {
            const int numEarly = (irBank == 0) ? 14 : 22;
            const double maxEarlyMs = (irBank == 0) ? 38.0 : 85.0;
            for (int e = 0; e < numEarly; ++e)
            {
                const double tMs = 3.5 + (maxEarlyMs - 3.5) * (static_cast<double>(e) / numEarly);
                const int idxL = std::clamp(static_cast<int>(tMs * 0.001 * fs), 1, n - 1);
                const int idxR = std::clamp(idxL + static_cast<int>((uni(rngR) * 3.0) * 0.001 * fs), 1, n - 1);
                const float amp = static_cast<float>(0.55 * std::exp(-tMs * 0.025) * (e % 2 == 0 ? 1.0 : -0.85));
                L[idxL] += amp;
                R[idxR] += amp * 0.94f;
            }
        }

        // Spring Tank dispersion chirps & modal resonances
        nbundle::dsp::Biquad64 springRes1L, springRes2L, springRes1R, springRes2R;
        springRes1L.setBandpass(fs, 340.0, 5.5);
        springRes2L.setBandpass(fs, 1180.0, 4.2);
        springRes1R.setBandpass(fs, 355.0, 5.5);
        springRes2R.setBandpass(fs, 1240.0, 4.2);

        for (int i = 0; i < n; ++i)
        {
            const double t = static_cast<double>(i) / fs;
            const double normT = static_cast<double>(i) / static_cast<double>(n - 1);

            double env = 1.0;
            if (irBank == 7)
            {
                // Reverse Swell: smooth exponential rise peaking at 92%, then smooth 8% fade-out
                if (normT < 0.92)
                    env = std::pow(normT / 0.92, 2.4);
                else
                    env = std::cos(((normT - 0.92) / 0.08) * (nbundle::dsp::kPi * 0.5));
            }
            else
            {
                const double attackSec = (irBank == 2) ? 0.001 : (irBank == 1 ? 0.022 : 0.008);
                const double attack = std::min(1.0, t / attackSec);
                env = attack * std::exp(-decayRate * t);
            }

            double nL = uni(rngL);
            double nR = uni(rngR);

            if (irBank == 3)
            {
                const double chirp = std::sin(nbundle::dsp::kTwoPi * (140.0 + 480.0 * std::exp(-8.0 * t)) * t) * std::exp(-6.0 * t);
                nL = 0.55 * nL + 1.8 * springRes1L.process(nL) + 1.2 * springRes2L.process(nL) + 0.35 * chirp;
                nR = 0.55 * nR + 1.8 * springRes1R.process(nR) + 1.2 * springRes2R.process(nR) - 0.32 * chirp;
            }

            double fL = hpL.process(lpL.process(nL));
            double fR = hpR.process(lpR.process(nR));

            const double cross = (irBank == 0) ? 0.25 : (irBank == 2 ? 0.18 : 0.08);
            const double outL = fL + cross * fR;
            const double outR = fR + cross * fL;

            L[i] += static_cast<float>(outL * env);
            R[i] += static_cast<float>(outR * env);
        }
    }
    else
    {
        // Guitar & Bass Cabinet IRs (4x12 V30, 1x12 Tweed, Bass 8x10)
        nbundle::dsp::Biquad64 hp, lp1, lp2, bodyPeak, midBite, notch;
        if (irBank == 4) // 4x12 V30 Cab
        {
            hp.setHighpass(fs, 82.0, 0.85);
            bodyPeak.setPeak(fs, 118.0, 1.6, 5.5);
            notch.setPeak(fs, 480.0, 1.4, -3.5);
            midBite.setPeak(fs, 2350.0, 1.8, 6.2);
            lp1.setLowpass(fs, 4600.0, 0.85);
            lp2.setLowpass(fs, 6200.0, 0.707);
        }
        else if (irBank == 5) // 1x12 Tweed Cab
        {
            hp.setHighpass(fs, 95.0, 0.75);
            bodyPeak.setPeak(fs, 165.0, 1.3, 4.5);
            notch.setPeak(fs, 620.0, 1.2, -2.0);
            midBite.setPeak(fs, 1450.0, 1.4, 4.8);
            lp1.setLowpass(fs, 4100.0, 0.78);
            lp2.setLowpass(fs, 5600.0, 0.707);
        }
        else // 6: Bass 8x10 Cab
        {
            hp.setHighpass(fs, 42.0, 0.90);
            bodyPeak.setPeak(fs, 68.0, 1.4, 6.0);
            notch.setPeak(fs, 380.0, 1.3, -4.0);
            midBite.setPeak(fs, 1750.0, 1.5, 3.8);
            lp1.setLowpass(fs, 3400.0, 0.80);
            lp2.setLowpass(fs, 4800.0, 0.707);
        }

        const int micOffset = std::max(1, static_cast<int>(std::round(0.00018 * fs)));
        const int refl1 = std::clamp(static_cast<int>(0.0042 * fs), 2, n - 1);
        const int refl2 = std::clamp(static_cast<int>(0.0115 * fs), 3, n - 1);

        for (int i = 0; i < n; ++i)
        {
            double excite = (i == 0) ? 1.0 : 0.0;
            if (i == refl1) excite += 0.14;
            if (i == refl2) excite -= 0.08;
            if (i > 2 && i < n / 2)
                excite += 0.012 * uni(rngL) * std::exp(-static_cast<double>(i) / (0.008 * fs));

            double y = lp2.process(lp1.process(midBite.process(notch.process(bodyPeak.process(hp.process(excite))))));
            const double fadeOut = (i > n - 32) ? static_cast<double>(n - 1 - i) / 32.0 : 1.0;
            y *= fadeOut;

            L[i] = static_cast<float>(y);
            const int rIdx = std::min(n - 1, i + micOffset);
            R[rIdx] += static_cast<float>(y * 0.96);
        }
    }

    // Normalize peak to 0.85 so waveform visualization & convolution are clean
    float maxPeak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < n; ++i)
            maxPeak = std::max(maxPeak, std::abs(ir.getSample(ch, i)));

    if (maxPeak > 1.0e-6f)
        ir.applyGain(0.85f / maxPeak);

    return ir;
}

void Processor::rebuildAndLoadIr(int irBank, int irBankB, float irBlendPct,
                                 float startPct, float trimPct, float attackMs,
                                 float stretchFactor, float decayPct, bool reverseIr,
                                 double targetSr)
{
    const double fs = std::max(8000.0, targetSr);
    const bool useCustomA = customIrActive.load(std::memory_order_acquire);
    const bool useCustomB = customIrBActive.load(std::memory_order_acquire);

    auto fetchSlot = [&](bool isSlotB, int bankIdx, double& outSr) -> juce::AudioBuffer<float>
    {
        const bool isCustom = isSlotB ? useCustomB : useCustomA;
        if (isCustom)
        {
            const juce::ScopedLock sl(customIrLock);
            const auto& slot = isSlotB ? customSlotB : customSlotA;
            if (slot.rawIr.getNumSamples() > 4)
            {
                juce::AudioBuffer<float> copy;
                copy.makeCopyOf(slot.rawIr);
                outSr = slot.sampleRate;
                return copy;
            }
        }
        outSr = fs;
        return generateBuiltInIr(bankIdx, fs);
    };

    juce::AudioBuffer<float> baseIr;
    double irSr = fs;
    const float blendFrac = std::clamp(irBlendPct * 0.01f, 0.0f, 1.0f);

    if (blendFrac <= 0.001f || (!useCustomA && !useCustomB && irBank == irBankB))
    {
        baseIr = fetchSlot(false, irBank, irSr);
    }
    else if (blendFrac >= 0.999f)
    {
        baseIr = fetchSlot(true, irBankB, irSr);
    }
    else
    {
        double srA = fs, srB = fs;
        auto irA = fetchSlot(false, irBank, srA);
        auto irB = fetchSlot(true, irBankB, srB);

        // Align both slots to targetSr via 4-point Hermite cubic resampling if needed
        if (std::abs(srA - fs) >= 1.0)
            irA = resampleBufferHermite(irA, srA, fs);
        if (std::abs(srB - fs) >= 1.0)
            irB = resampleBufferHermite(irB, srB, fs);

        const int outCh = (irA.getNumChannels() >= 4 || irB.getNumChannels() >= 4) ? 4 : 2;
        if (outCh == 4)
        {
            if (irA.getNumChannels() < 4) irA = promoteToFourChannels(irA);
            if (irB.getNumChannels() < 4) irB = promoteToFourChannels(irB);
        }

        const int lenA = irA.getNumSamples();
        const int lenB = irB.getNumSamples();
        const int maxLen = std::max(lenA, lenB);

        baseIr.setSize(outCh, maxLen);
        baseIr.clear();

        const float theta = blendFrac * (static_cast<float>(nbundle::dsp::kPi) * 0.5f);
        const float gA = std::cos(theta);
        const float gB = std::sin(theta);

        for (int ch = 0; ch < outCh; ++ch)
        {
            auto* dst = baseIr.getWritePointer(ch);
            const auto* srcA = irA.getReadPointer(ch < irA.getNumChannels() ? ch : 0);
            const auto* srcB = irB.getReadPointer(ch < irB.getNumChannels() ? ch : 0);
            for (int i = 0; i < lenA; ++i)
                dst[i] += srcA[i] * gA;
            for (int i = 0; i < lenB; ++i)
                dst[i] += srcB[i] * gB;
        }

        float maxPeak = 0.0f;
        for (int ch = 0; ch < outCh; ++ch)
            for (int i = 0; i < maxLen; ++i)
                maxPeak = std::max(maxPeak, std::abs(baseIr.getSample(ch, i)));
        if (maxPeak > 1.0e-6f)
            baseIr.applyGain(0.85f / maxPeak);

        irSr = fs;
    }

    // Apply IR time stretch (0.5x .. 2.0x) using 4-point Hermite cubic interpolation
    const int irChannels = (baseIr.getNumChannels() >= 4) ? 4 : 2;
    const float stretch = std::clamp(stretchFactor, 0.5f, 2.0f);
    if (std::abs(stretch - 1.0f) > 0.005f)
    {
        const int srcLen = baseIr.getNumSamples();
        const int dstLen = std::clamp(static_cast<int>(std::round(srcLen * stretch)),
                                      32,
                                      static_cast<int>(irSr * 16.0));
        juce::AudioBuffer<float> stretched(irChannels, dstLen);
        const int srcCh = baseIr.getNumChannels();
        for (int ch = 0; ch < irChannels; ++ch)
        {
            const float* src = baseIr.getReadPointer(ch < srcCh ? ch : 0);
            float* dst = stretched.getWritePointer(ch);
            for (int i = 0; i < dstLen; ++i)
            {
                const double srcPos = static_cast<double>(i) / static_cast<double>(stretch);
                const int i0 = std::clamp(static_cast<int>(std::floor(srcPos)), 0, srcLen - 1);
                const int im1 = std::max(0, i0 - 1);
                const int i1  = std::min(srcLen - 1, i0 + 1);
                const int i2  = std::min(srcLen - 1, i0 + 2);
                const float frac = static_cast<float>(srcPos - i0);
                dst[i] = hermite4f(src[im1], src[i0], src[i1], src[i2], frac);
            }
        }
        baseIr = std::move(stretched);
    }

    // Start Trim (0..50%) & End Trim (10..100%)
    const int origSamples = baseIr.getNumSamples();
    const float startFrac = std::clamp(startPct * 0.01f, 0.0f, 0.50f);
    const float trimFrac  = std::clamp(trimPct  * 0.01f, 0.10f, 1.0f);
    const int endSample   = std::clamp(static_cast<int>(std::round(origSamples * trimFrac)), 32, origSamples);
    const int startSample = std::clamp(static_cast<int>(std::round(origSamples * startFrac)),
                                       0, std::max(0, endSample - 32));
    const int trimmedSamples = std::max(32, endSample - startSample);

    juce::AudioBuffer<float> shaped(irChannels, trimmedSamples);
    for (int ch = 0; ch < irChannels; ++ch)
    {
        const int srcCh = (ch < baseIr.getNumChannels()) ? ch : 0;
        shaped.copyFrom(ch, 0, baseIr, srcCh, startSample, trimmedSamples);
    }

    // Apply Attack Fade-In (0..200 ms raised-cosine envelope)
    const float clampedAttackMs = std::clamp(attackMs, 0.0f, 200.0f);
    if (clampedAttackMs > 0.1f)
    {
        const int attSamples = std::min(trimmedSamples / 2,
                                        std::max(1, static_cast<int>(std::round(clampedAttackMs * 0.001 * irSr))));
        for (int i = 0; i < attSamples; ++i)
        {
            const float g = 0.5f - 0.5f * std::cos(static_cast<float>(nbundle::dsp::kPi)
                                                   * static_cast<float>(i) / static_cast<float>(attSamples));
            for (int ch = 0; ch < irChannels; ++ch)
                shaped.setSample(ch, i, shaped.getSample(ch, i) * g);
        }
    }

    // Apply Decay / Damping envelope (100% = untouched, <100% = exponential damping)
    const float decayFrac = std::clamp(decayPct * 0.01f, 0.10f, 1.0f);
    if (decayFrac < 0.995f)
    {
        const double dampCoeff = (1.0 - static_cast<double>(decayFrac)) * 6.5;
        for (int i = 0; i < trimmedSamples; ++i)
        {
            const double norm = static_cast<double>(i) / static_cast<double>(std::max(1, trimmedSamples - 1));
            const float env = static_cast<float>(std::exp(-dampCoeff * norm));
            for (int ch = 0; ch < irChannels; ++ch)
                shaped.setSample(ch, i, shaped.getSample(ch, i) * env);
        }
    }

    // Short fade-out at the end to avoid truncation click
    const int fadeLen = std::min(64, trimmedSamples / 4);
    for (int i = 0; i < fadeLen; ++i)
    {
        const float g = static_cast<float>(fadeLen - i) / static_cast<float>(fadeLen);
        const int idx = trimmedSamples - 1 - i;
        for (int ch = 0; ch < irChannels; ++ch)
            shaped.setSample(ch, idx, shaped.getSample(ch, idx) * g);
    }

    // Reverse IR if toggled
    if (reverseIr)
    {
        for (int ch = 0; ch < irChannels; ++ch)
        {
            auto* data = shaped.getWritePointer(ch);
            std::reverse(data, data + trimmedSamples);
        }
    }

    // Update OLED waveform snapshot (downsampled envelope of full stretched IR with active region)
    {
        std::array<float, kWaveformPoints> wf {};
        const float invCh = 1.0f / static_cast<float>(irChannels);
        for (int p = 0; p < kWaveformPoints; ++p)
        {
            const int start = (p * origSamples) / kWaveformPoints;
            const int end = std::max(start + 1, ((p + 1) * origSamples) / kWaveformPoints);
            float peak = 0.0f;
            for (int i = start; i < end && i < origSamples; ++i)
            {
                float sum = 0.0f;
                for (int ch = 0; ch < irChannels; ++ch)
                    sum += std::abs(baseIr.getSample(ch < baseIr.getNumChannels() ? ch : 0, i));
                const float m = sum * invCh;
                if (m > peak) peak = m;
            }
            wf[static_cast<size_t>(p)] = peak;
        }

        // Apply active window shaping (attack + decay) onto the waveform preview
        const int startPt = std::clamp(static_cast<int>(std::round(startFrac * kWaveformPoints)), 0, kWaveformPoints - 1);
        const int endPt   = std::clamp(static_cast<int>(std::round(trimFrac * kWaveformPoints)), startPt + 1, kWaveformPoints);
        const int spanPts = std::max(1, endPt - startPt);
        const float attPts = (clampedAttackMs > 0.1f && origSamples > 0)
            ? static_cast<float>((clampedAttackMs * 0.001 * irSr) / static_cast<double>(origSamples) * kWaveformPoints)
            : 0.0f;
        const double dampCoeff = (decayFrac < 0.995f) ? ((1.0 - static_cast<double>(decayFrac)) * 6.5) : 0.0;

        for (int p = startPt; p < endPt; ++p)
        {
            float env = 1.0f;
            const float localP = static_cast<float>(p - startPt);
            if (attPts > 0.5f && localP < attPts)
                env *= 0.5f - 0.5f * std::cos(static_cast<float>(nbundle::dsp::kPi) * localP / attPts);
            if (dampCoeff > 0.0)
                env *= static_cast<float>(std::exp(-dampCoeff * (static_cast<double>(p - startPt) / static_cast<double>(spanPts))));
            wf[static_cast<size_t>(p)] *= env;
        }

        if (reverseIr && endPt > startPt + 1)
            std::reverse(wf.begin() + startPt, wf.begin() + endPt);

        float wfMax = 0.0f;
        for (float v : wf) wfMax = std::max(wfMax, v);
        if (wfMax > 1.0e-6f)
            for (float& v : wf) v /= wfMax;

        const juce::SpinLock::ScopedLockType sl(waveformLock);
        irWaveform = wf;
    }

    activeIrLengthMs.store(static_cast<float>(trimmedSamples * 1000.0 / irSr), std::memory_order_relaxed);

    auto computeKWeightedAutoNorm = [&](const juce::AudioBuffer<float>& buf, double bufSr, double engineScale) -> float
    {
        const int chCount = buf.getNumChannels();
        const int nSamps = buf.getNumSamples();
        double kEnergyTotal = 0.0;
        for (int ch = 0; ch < chCount; ++ch)
        {
            nbundle::dsp::KWeightFilter kw;
            kw.prepare(bufSr);
            const float* ptr = buf.getReadPointer(ch);
            for (int i = 0; i < nSamps; ++i)
            {
                const double y = kw.process(static_cast<double>(ptr[i]) * engineScale);
                kEnergyTotal += y * y;
            }
        }
        // Mean K-weighted energy per stereo output channel (both 2-ch and 4-ch sum to 2 outputs)
        const double meanKEnergy = kEnergyTotal * 0.5;
        const double kRms = std::sqrt(std::max(0.0, meanKEnergy));
        if (kRms <= 1.0e-7)
            return 1.0f;
        return static_cast<float>(std::clamp(0.125 / kRms, 0.01, 4096.0));
    };

    if (irChannels == 4)
    {
        // True Stereo 4-channel IR:
        // Normalize globally across all 4 channels so L->(LL,LR) and R->(RL,RR) keep exact relative balance
        double energySum = 0.0;
        for (int ch = 0; ch < 4; ++ch)
        {
            const float* ptr = shaped.getReadPointer(ch);
            for (int i = 0; i < trimmedSamples; ++i)
                energySum += static_cast<double>(ptr[i]) * static_cast<double>(ptr[i]);
        }
        const double meanChannelEnergy = energySum / 4.0;
        if (meanChannelEnergy > 1.0e-12)
        {
            // Match JUCE's 0.125/sqrt(E) normalization, scaled by 1/sqrt(2) for 2-engine sum
            const float normGain = static_cast<float>((0.125 / std::sqrt(2.0)) / std::sqrt(meanChannelEnergy));
            shaped.applyGain(normGain);
        }

        irAutoNormGain.store(computeKWeightedAutoNorm(shaped, irSr, 1.0), std::memory_order_release);

        juce::AudioBuffer<float> irL(2, trimmedSamples);
        juce::AudioBuffer<float> irR(2, trimmedSamples);
        irL.copyFrom(0, 0, shaped, 0, 0, trimmedSamples); // LL
        irL.copyFrom(1, 0, shaped, 1, 0, trimmedSamples); // LR
        irR.copyFrom(0, 0, shaped, 2, 0, trimmedSamples); // RL
        irR.copyFrom(1, 0, shaped, 3, 0, trimmedSamples); // RR

        convL.loadImpulseResponse(std::move(irL), irSr,
                                  juce::dsp::Convolution::Stereo::yes,
                                  juce::dsp::Convolution::Trim::no,
                                  juce::dsp::Convolution::Normalise::no);
        convR.loadImpulseResponse(std::move(irR), irSr,
                                  juce::dsp::Convolution::Stereo::yes,
                                  juce::dsp::Convolution::Trim::no,
                                  juce::dsp::Convolution::Normalise::no);
        trueStereoActive.store(true, std::memory_order_release);
    }
    else
    {
        // Account for JUCE Convolution::Normalise::yes exact scaling (0.125 / sqrt(maxSumSq) when >= 1e-8)
        double maxSumSq = 0.0;
        for (int ch = 0; ch < 2; ++ch)
        {
            double chSumSq = 0.0;
            const float* ptr = shaped.getReadPointer(ch);
            for (int i = 0; i < trimmedSamples; ++i)
                chSumSq += static_cast<double>(ptr[i]) * static_cast<double>(ptr[i]);
            maxSumSq = std::max(maxSumSq, chSumSq);
        }
        const double juceNormScale = (maxSumSq < 1.0e-8) ? 1.0 : (0.125 / std::sqrt(maxSumSq));
        irAutoNormGain.store(computeKWeightedAutoNorm(shaped, irSr, juceNormScale), std::memory_order_release);

        convL.loadImpulseResponse(std::move(shaped), irSr,
                                  juce::dsp::Convolution::Stereo::yes,
                                  juce::dsp::Convolution::Trim::no,
                                  juce::dsp::Convolution::Normalise::yes);
        trueStereoActive.store(false, std::memory_order_release);
    }
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        const juce::AudioBuffer<float>* sidechainBuffer,
                        juce::AudioProcessorValueTreeState& apvts,
                        double hostBpm)
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    const bool  power        = nbundle::dsp::loadBool (apvts, params::kPower,        true);
    const int   irBank       = nbundle::dsp::loadInt  (apvts, params::kIrBank,       1);
    const int   irBankB      = nbundle::dsp::loadInt  (apvts, params::kIrBankB,      2);
    const float irBlend      = nbundle::dsp::loadFloat(apvts, params::kIrBlend,      0.0f);
    const bool  irAutoNorm   = nbundle::dsp::loadBool (apvts, params::kIrAutoNorm,   false);
    const float preDelayMs   = nbundle::dsp::loadFloat(apvts, params::kPreDelay,     12.0f);
    const bool  preDelaySync = nbundle::dsp::loadBool (apvts, params::kPreDelaySync, false);
    const int   preDelayDiv  = std::clamp(nbundle::dsp::loadInt(apvts, params::kPreDelayDiv, 3),
                                          0, params::kPreDelayDivCount - 1);
    const float irStart      = nbundle::dsp::loadFloat(apvts, params::kIrStart,      0.0f);
    const float irTrim       = nbundle::dsp::loadFloat(apvts, params::kIrTrim,       100.0f);
    const float irAttack     = nbundle::dsp::loadFloat(apvts, params::kIrAttack,     0.0f);
    const float irStretch    = nbundle::dsp::loadFloat(apvts, params::kIrStretch,    1.0f);
    const float decay        = nbundle::dsp::loadFloat(apvts, params::kDecay,        100.0f);
    const bool  reverseIr    = nbundle::dsp::loadBool (apvts, params::kReverse,      false);
    const float hpfHz        = nbundle::dsp::loadFloat(apvts, params::kHpf,          60.0f);
    const float eqLowDb      = nbundle::dsp::loadFloat(apvts, params::kEqLowGain,    0.0f);
    const float eqMidDb      = nbundle::dsp::loadFloat(apvts, params::kEqMidGain,    0.0f);
    const float eqHighDb     = nbundle::dsp::loadFloat(apvts, params::kEqHighGain,   0.0f);
    const float lpfHz        = nbundle::dsp::loadFloat(apvts, params::kLpf,          14000.0f);
    const float widthPct     = nbundle::dsp::loadFloat(apvts, params::kWidth,        100.0f);
    const float tailModPct   = nbundle::dsp::loadFloat(apvts, params::kTailMod,      0.0f);
    const float duckPct      = nbundle::dsp::loadFloat(apvts, params::kDuck,         0.0f);
    const bool  extSc        = nbundle::dsp::loadBool (apvts, params::kExtSc,        false);
    const float mixPct       = nbundle::dsp::loadFloat(apvts, params::kMix,          38.0f);
    const bool  killDry      = nbundle::dsp::loadBool (apvts, params::kKillDry,      false);
    const float outDb        = nbundle::dsp::loadFloat(apvts, params::kOutput,       0.0f);

    // Measure input peak
    float inPeakL = 0.0f, inPeakR = 0.0f;
    {
        const float* inL = buffer.getReadPointer(0);
        const float* inR = buffer.getReadPointer(numCh > 1 ? 1 : 0);
        for (int i = 0; i < numSamples; ++i)
        {
            inPeakL = std::max(inPeakL, std::abs(inL[i]));
            inPeakR = std::max(inPeakR, std::abs(inR[i]));
        }
    }

    // Lock-free check if IR parameters changed -> signal background worker thread (ZERO audio-thread rebuild/locks)
    const bool curCustomActive = customIrActive.load(std::memory_order_acquire);
    const bool curCustomBActive = customIrBActive.load(std::memory_order_acquire);
    const uint32_t curCustomSerial = customIrSerial.load(std::memory_order_acquire);
    const uint32_t curCustomBSerial = customIrBSerial.load(std::memory_order_acquire);
    const bool blendActive = (irBlend > 0.01f || lastIrBlend > 0.01f);

    const bool needRebuild = forceRebuild.exchange(false, std::memory_order_acq_rel)
                          || (irBank != lastIrBank && !curCustomActive)
                          || (irBankB != lastIrBankB && !curCustomBActive && blendActive)
                          || std::abs(irBlend - lastIrBlend) > 0.25f
                          || std::abs(irStart - lastIrStart) > 0.25f
                          || std::abs(irTrim - lastIrTrim) > 0.25f
                          || std::abs(irAttack - lastIrAttack) > 0.25f
                          || std::abs(irStretch - lastIrStretch) > 0.005f
                          || std::abs(decay - lastDecay) > 0.25f
                          || (reverseIr != lastReverse)
                          || (curCustomActive != lastCustomActive)
                          || (curCustomActive && curCustomSerial != lastCustomSerial)
                          || (curCustomBActive != lastCustomBActive)
                          || (curCustomBActive && curCustomBSerial != lastCustomBSerial);

    if (needRebuild)
    {
        lastIrBank = irBank;
        lastIrBankB = irBankB;
        lastIrBlend = irBlend;
        lastIrStart = irStart;
        lastIrTrim = irTrim;
        lastIrAttack = irAttack;
        lastIrStretch = irStretch;
        lastDecay = decay;
        lastReverse = reverseIr;
        lastCustomActive = curCustomActive;
        lastCustomBActive = curCustomBActive;
        lastCustomSerial = curCustomSerial;
        lastCustomBSerial = curCustomBSerial;

        reqIrBank.store(irBank, std::memory_order_relaxed);
        reqIrBankB.store(irBankB, std::memory_order_relaxed);
        reqIrBlend.store(irBlend, std::memory_order_relaxed);
        reqIrStart.store(irStart, std::memory_order_relaxed);
        reqIrTrim.store(irTrim, std::memory_order_relaxed);
        reqIrAttack.store(irAttack, std::memory_order_relaxed);
        reqIrStretch.store(irStretch, std::memory_order_relaxed);
        reqDecay.store(decay, std::memory_order_relaxed);
        reqReverse.store(reverseIr, std::memory_order_relaxed);
        reqSampleRate.store(sr, std::memory_order_relaxed);

        irDirty.store(true, std::memory_order_release);
        irWakeEvent.signal();
    }

    if (!power)
    {
        meterInL.store(peakToDb(inPeakL), std::memory_order_relaxed);
        meterInR.store(peakToDb(inPeakR), std::memory_order_relaxed);
        meterOutL.store(peakToDb(inPeakL), std::memory_order_relaxed);
        meterOutR.store(peakToDb(inPeakR), std::memory_order_relaxed);
        meterWetL.store(-60.0f, std::memory_order_relaxed);
        meterWetR.store(-60.0f, std::memory_order_relaxed);
        meterDuckGrDb.store(0.0f, std::memory_order_relaxed);
        return;
    }

    // Compute effective pre-delay (ms or tempo-synced)
    double effPreDelayMs = static_cast<double>(preDelayMs);
    if (preDelaySync)
    {
        const double clampedBpm = std::clamp(hostBpm > 1.0 ? hostBpm : 120.0, 20.0, 300.0);
        const double beatMs = 60000.0 / clampedBpm;
        effPreDelayMs = std::clamp(beatMs * params::kPreDelayDivBeats[static_cast<size_t>(preDelayDiv)], 0.0, 1000.0);
    }
    activePreDelayMs.store(static_cast<float>(effPreDelayMs), std::memory_order_relaxed);

    // Update tone filters (HPF, 3-band Tail EQ, LPF) & smoothed parameters
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto idx = static_cast<size_t>(ch);
        hpfFilter[idx].setHighpass(sr, static_cast<double>(hpfHz), 0.70710678);
        eqLowFilter[idx].setShelf(sr, params::kEqLowFreqHz, params::kEqShelfQ, static_cast<double>(eqLowDb), false);
        eqMidFilter[idx].setPeak(sr, params::kEqMidFreqHz, params::kEqMidQ, static_cast<double>(eqMidDb));
        eqHighFilter[idx].setShelf(sr, params::kEqHighFreqHz, params::kEqShelfQ, static_cast<double>(eqHighDb), true);
        lpfFilter[idx].setLowpass(sr, static_cast<double>(lpfHz), 0.70710678);
    }

    smoothMix.setTargetValue(killDry ? 1.0f : std::clamp(mixPct * 0.01f, 0.0f, 1.0f));
    smoothWidth.setTargetValue(std::clamp(widthPct * 0.01f, 0.0f, 2.0f));
    smoothOutGain.setTargetValue(static_cast<float>(nbundle::dsp::dbToLin(static_cast<double>(outDb))));
    smoothPreDelaySamp.setTargetValue(static_cast<float>(std::clamp(effPreDelayMs * 0.001 * sr,
                                                                     0.0,
                                                                     static_cast<double>(preDelayMaxSamples - 8))));
    smoothTailMod.setTargetValue(std::clamp(tailModPct * 0.01f, 0.0f, 1.0f));
    smoothDuck.setTargetValue(std::clamp(duckPct * 0.01f, 0.0f, 1.0f));
    smoothAutoNormGain.setTargetValue(irAutoNorm ? irAutoNormGain.load(std::memory_order_acquire) : 1.0f);

    const bool useExtSc = extSc && sidechainBuffer != nullptr
                       && sidechainBuffer->getNumChannels() > 0
                       && sidechainBuffer->getNumSamples() >= numSamples;
    const float* scPtrL = useExtSc ? sidechainBuffer->getReadPointer(0) : nullptr;
    const float* scPtrR = useExtSc ? sidechainBuffer->getReadPointer(sidechainBuffer->getNumChannels() > 1 ? 1 : 0) : nullptr;

    const bool isTrueStereo = trueStereoActive.load(std::memory_order_acquire);

    float outPeakL = 0.0f, outPeakR = 0.0f;
    float wetPeakL = 0.0f, wetPeakR = 0.0f;
    float maxDuckGrDb = 0.0f;

    // Process in chunks of at most maxBlock so we NEVER allocate on the audio thread
    const int chunkCap = std::max(16, dryBuffer.getNumSamples());
    for (int offset = 0; offset < numSamples; offset += chunkCap)
    {
        const int blockN = std::min(chunkCap, numSamples - offset);

        dryBuffer.copyFrom(0, 0, buffer, 0, offset, blockN);
        dryBuffer.copyFrom(1, 0, buffer, numCh > 1 ? 1 : 0, offset, blockN);

        if (isTrueStereo)
        {
            // True Stereo (4-ch): convL processes L -> (LL, LR), convR processes R -> (RL, RR)
            tsBufL.copyFrom(0, 0, dryBuffer, 0, 0, blockN);
            tsBufL.copyFrom(1, 0, dryBuffer, 0, 0, blockN);
            tsBufR.copyFrom(0, 0, dryBuffer, 1, 0, blockN);
            tsBufR.copyFrom(1, 0, dryBuffer, 1, 0, blockN);

            {
                juce::dsp::AudioBlock<float> blkL(tsBufL.getArrayOfWritePointers(), 2, static_cast<size_t>(blockN));
                juce::dsp::ProcessContextReplacing<float> ctxL(blkL);
                convL.process(ctxL);
            }
            {
                juce::dsp::AudioBlock<float> blkR(tsBufR.getArrayOfWritePointers(), 2, static_cast<size_t>(blockN));
                juce::dsp::ProcessContextReplacing<float> ctxR(blkR);
                convR.process(ctxR);
            }

            auto* wL = wetBuffer.getWritePointer(0);
            auto* wR = wetBuffer.getWritePointer(1);
            const auto* ll = tsBufL.getReadPointer(0);
            const auto* lr = tsBufL.getReadPointer(1);
            const auto* rl = tsBufR.getReadPointer(0);
            const auto* rr = tsBufR.getReadPointer(1);
            for (int i = 0; i < blockN; ++i)
            {
                wL[i] = ll[i] + rl[i];
                wR[i] = lr[i] + rr[i];
            }
        }
        else
        {
            wetBuffer.copyFrom(0, 0, dryBuffer, 0, 0, blockN);
            wetBuffer.copyFrom(1, 0, dryBuffer, 1, 0, blockN);

            juce::dsp::AudioBlock<float> wetBlock(wetBuffer.getArrayOfWritePointers(), 2, static_cast<size_t>(blockN));
            juce::dsp::ProcessContextReplacing<float> ctx(wetBlock);
            convL.process(ctx);
        }

        auto* outL = buffer.getWritePointer(0) + offset;
        auto* outR = (numCh > 1) ? (buffer.getWritePointer(1) + offset) : nullptr;
        const auto* dryL = dryBuffer.getReadPointer(0);
        const auto* dryR = dryBuffer.getReadPointer(1);
        const auto* wetL = wetBuffer.getReadPointer(0);
        const auto* wetR = wetBuffer.getReadPointer(1);

        for (int i = 0; i < blockN; ++i)
        {
            const float mix = smoothMix.getNextValue();
            const float width = smoothWidth.getNextValue();
            const float outGain = smoothOutGain.getNextValue();
            const float pdSamp = smoothPreDelaySamp.getNextValue();
            const float tailMod = smoothTailMod.getNextValue();
            const float duckAmt = smoothDuck.getNextValue();
            const double autoNormGain = static_cast<double>(smoothAutoNormGain.getNextValue());

            // Write convolved wet to pre-delay ring buffer
            preDelayBufL[static_cast<size_t>(preDelayWritePos)] = wetL[i];
            preDelayBufR[static_cast<size_t>(preDelayWritePos)] = wetR[i];

            double delL = static_cast<double>(wetL[i]);
            double delR = static_cast<double>(wetR[i]);
            if (pdSamp > 0.5f)
            {
                delL = readDelayHermite(preDelayBufL, preDelayMaxSamples, preDelayWritePos, static_cast<double>(pdSamp));
                delR = readDelayHermite(preDelayBufR, preDelayMaxSamples, preDelayWritePos, static_cast<double>(pdSamp));
            }
            preDelayWritePos = (preDelayWritePos + 1) % preDelayMaxSamples;

            delL *= autoNormGain;
            delR *= autoNormGain;

            // Tone filters (HPF -> 3-band Tail EQ -> LPF -> DC block) on wet
            double fL = hpfFilter[0].process(delL);
            fL = eqLowFilter[0].process(fL);
            fL = eqMidFilter[0].process(fL);
            fL = eqHighFilter[0].process(fL);
            fL = dcBlocker[0].process(lpfFilter[0].process(fL));

            double fR = hpfFilter[1].process(delR);
            fR = eqLowFilter[1].process(fR);
            fR = eqMidFilter[1].process(fR);
            fR = eqHighFilter[1].process(fR);
            fR = dcBlocker[1].process(lpfFilter[1].process(fR));

            // Stereo Tail Modulation (4-point Hermite cubic chorus / pitch-drift)
            modBufL[static_cast<size_t>(modWritePos)] = static_cast<float>(fL);
            modBufR[static_cast<size_t>(modWritePos)] = static_cast<float>(fR);
            if (tailMod > 0.001f)
            {
                const double lfoHz = 0.45 + 0.75 * static_cast<double>(tailMod);
                const double phaseInc = lfoHz / sr;
                modPhaseL += phaseInc;
                if (modPhaseL >= 1.0) modPhaseL -= 1.0;
                modPhaseR += phaseInc;
                if (modPhaseR >= 1.0) modPhaseR -= 1.0;

                const double modDepthMs = 3.5 * static_cast<double>(tailMod);
                const double delSampL = (6.0 + modDepthMs * std::sin(nbundle::dsp::kTwoPi * modPhaseL)) * 0.001 * sr;
                const double delSampR = (6.0 + modDepthMs * std::sin(nbundle::dsp::kTwoPi * modPhaseR)) * 0.001 * sr;

                const double mL = readDelayHermite(modBufL, modMaxSamples, modWritePos, delSampL);
                const double mR = readDelayHermite(modBufR, modMaxSamples, modWritePos, delSampR);
                const double modMix = 0.65 * static_cast<double>(tailMod);
                fL = fL * (1.0 - modMix) + mL * modMix;
                fR = fR * (1.0 - modMix) + mR * modMix;
            }
            modWritePos = (modWritePos + 1) % modMaxSamples;

            // Stereo Width (M/S)
            const double mid = 0.5 * (fL + fR);
            const double side = 0.5 * (fL - fR) * static_cast<double>(width);
            float wL = static_cast<float>(mid + side);
            float wR = static_cast<float>(mid - side);

            // Envelope Ducking (internal dry or external stereo sidechain)
            const int scIdx = offset + i;
            const double detAbs = useExtSc
                ? static_cast<double>(std::max(std::abs(scPtrL[scIdx]), std::abs(scPtrR[scIdx])))
                : static_cast<double>(std::max(std::abs(dryL[i]), std::abs(dryR[i])));
            const double envCoeff = (detAbs > duckEnv) ? duckAttCoeff : duckRelCoeff;
            duckEnv = envCoeff * duckEnv + (1.0 - envCoeff) * detAbs;
            if (duckAmt > 0.001f)
            {
                const double envDb = nbundle::dsp::linToDb(std::max(1.0e-5, duckEnv));
                const double overDb = std::max(0.0, envDb + 36.0);
                const double grDb = std::min(24.0, overDb * 0.65 * static_cast<double>(duckAmt));
                const float duckGain = static_cast<float>(nbundle::dsp::dbToLin(-grDb));
                wL *= duckGain;
                wR *= duckGain;
                maxDuckGrDb = std::max(maxDuckGrDb, static_cast<float>(grDb));
            }

            wetPeakL = std::max(wetPeakL, std::abs(wL));
            wetPeakR = std::max(wetPeakR, std::abs(wR));

            const float dryGain = killDry ? 0.0f : (1.0f - mix);
            const float finalL = (dryL[i] * dryGain + wL * mix) * outGain;
            const float finalR = (dryR[i] * dryGain + wR * mix) * outGain;

            outL[i] = finalL;
            outPeakL = std::max(outPeakL, std::abs(finalL));
            if (outR != nullptr)
            {
                outR[i] = finalR;
                outPeakR = std::max(outPeakR, std::abs(finalR));
            }
            else
            {
                outPeakR = outPeakL;
            }
        }
    }

    meterInL.store(peakToDb(inPeakL), std::memory_order_relaxed);
    meterInR.store(peakToDb(inPeakR), std::memory_order_relaxed);
    meterOutL.store(peakToDb(outPeakL), std::memory_order_relaxed);
    meterOutR.store(peakToDb(outPeakR), std::memory_order_relaxed);
    meterWetL.store(peakToDb(wetPeakL), std::memory_order_relaxed);
    meterWetR.store(peakToDb(wetPeakR), std::memory_order_relaxed);
    meterDuckGrDb.store(maxDuckGrDb, std::memory_order_relaxed);
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot s;
    s.inLDb = meterInL.load(std::memory_order_relaxed);
    s.inRDb = meterInR.load(std::memory_order_relaxed);
    s.outLDb = meterOutL.load(std::memory_order_relaxed);
    s.outRDb = meterOutR.load(std::memory_order_relaxed);
    s.wetLDb = meterWetL.load(std::memory_order_relaxed);
    s.wetRDb = meterWetR.load(std::memory_order_relaxed);
    s.duckGrDb = meterDuckGrDb.load(std::memory_order_relaxed);
    s.irLengthMs = activeIrLengthMs.load(std::memory_order_relaxed);
    s.effectivePreDelayMs = activePreDelayMs.load(std::memory_order_relaxed);
    s.customIrActive = customIrActive.load(std::memory_order_relaxed);
    s.customIrBActive = customIrBActive.load(std::memory_order_relaxed);
    s.trueStereoActive = trueStereoActive.load(std::memory_order_relaxed);
    return s;
}

std::array<float, Processor::kWaveformPoints> Processor::getIrWaveform() const noexcept
{
    const juce::SpinLock::ScopedLockType sl(waveformLock);
    return irWaveform;
}

double Processor::getColorEqMagnitude(double freqHz, float hpfHz, float lpfHz,
                                      float eqLowDb, float eqMidDb, float eqHighDb) const noexcept
{
    nbundle::dsp::Biquad64 hp, low, mid, high, lp;
    hp.setHighpass(sr, static_cast<double>(hpfHz), 0.70710678);
    low.setShelf(sr, params::kEqLowFreqHz, params::kEqShelfQ, static_cast<double>(eqLowDb), false);
    mid.setPeak(sr, params::kEqMidFreqHz, params::kEqMidQ, static_cast<double>(eqMidDb));
    high.setShelf(sr, params::kEqHighFreqHz, params::kEqShelfQ, static_cast<double>(eqHighDb), true);
    lp.setLowpass(sr, static_cast<double>(lpfHz), 0.70710678);
    return hp.magnitudeAt(freqHz, sr)
         * low.magnitudeAt(freqHz, sr)
         * mid.magnitudeAt(freqHz, sr)
         * high.magnitudeAt(freqHz, sr)
         * lp.magnitudeAt(freqHz, sr);
}
} // namespace NConv

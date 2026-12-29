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
    const double clampedDelay = std::clamp(delaySamps, 0.0, static_cast<double>(bufSize - 4));

    // For delays < 2.0 samples, avoid reading past writePos (which would fetch stale wrap-around samples!).
    // Linear interpolation between writePos (d=0), writePos-1 (d=1), writePos-2 (d=2) is exact and continuous at d=2.0.
    if (clampedDelay < 2.0)
    {
        const int dInt = static_cast<int>(std::floor(clampedDelay));
        const double frac = clampedDelay - static_cast<double>(dInt);
        const int idx0 = (writePos - dInt + bufSize) % bufSize;
        const int idx1 = (writePos - dInt - 1 + bufSize) % bufSize;
        const double s0 = static_cast<double>(buf[static_cast<size_t>(idx0)]);
        const double s1 = static_cast<double>(buf[static_cast<size_t>(idx1)]);
        return s0 + frac * (s1 - s0);
    }

    double rp = static_cast<double>(writePos) - clampedDelay;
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

void Processor::CachedParams::ensureBound(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    if (boundApvts == &apvts)
        return;
    boundApvts = &apvts;
    power.bind(apvts, params::kPower, 1.0f);
    irBank.bind(apvts, params::kIrBank, 1.0f);
    irBankB.bind(apvts, params::kIrBankB, 2.0f);
    irBlend.bind(apvts, params::kIrBlend, 0.0f);
    irAutoNorm.bind(apvts, params::kIrAutoNorm, 0.0f);
    preDelay.bind(apvts, params::kPreDelay, 12.0f);
    preDelaySync.bind(apvts, params::kPreDelaySync, 0.0f);
    preDelayDiv.bind(apvts, params::kPreDelayDiv, 3.0f);
    irStart.bind(apvts, params::kIrStart, 0.0f);
    irTrim.bind(apvts, params::kIrTrim, 100.0f);
    irAttack.bind(apvts, params::kIrAttack, 0.0f);
    irStretch.bind(apvts, params::kIrStretch, 1.0f);
    decay.bind(apvts, params::kDecay, 100.0f);
    decayLow.bind(apvts, params::kDecayLow, 100.0f);
    decayHigh.bind(apvts, params::kDecayHigh, 100.0f);
    erSplitMs.bind(apvts, params::kErSplitMs, 55.0f);
    erGainDb.bind(apvts, params::kErGainDb, 0.0f);
    lateGainDb.bind(apvts, params::kLateGainDb, 0.0f);
    reverse.bind(apvts, params::kReverse, 0.0f);
    hpf.bind(apvts, params::kHpf, 60.0f);
    eqLowGain.bind(apvts, params::kEqLowGain, 0.0f);
    eqMidGain.bind(apvts, params::kEqMidGain, 0.0f);
    eqHighGain.bind(apvts, params::kEqHighGain, 0.0f);
    lpf.bind(apvts, params::kLpf, 14000.0f);
    width.bind(apvts, params::kWidth, 100.0f);
    tailMod.bind(apvts, params::kTailMod, 0.0f);
    duck.bind(apvts, params::kDuck, 0.0f);
    extSc.bind(apvts, params::kExtSc, 0.0f);
    mix.bind(apvts, params::kMix, 38.0f);
    killDry.bind(apvts, params::kKillDry, 0.0f);
    output.bind(apvts, params::kOutput, 0.0f);
}

void Processor::TailEqModel::configure(double srIn, float hpfHz, float lpfHz,
                                       float eqLowDb, float eqMidDb, float eqHighDb) noexcept
{
    sampleRate = std::max(8000.0, srIn);
    hp.setHighpass(sampleRate, static_cast<double>(hpfHz), 0.70710678);
    low.setShelf(sampleRate, params::kEqLowFreqHz, params::kEqShelfQ, static_cast<double>(eqLowDb), false);
    mid.setPeak(sampleRate, params::kEqMidFreqHz, params::kEqMidQ, static_cast<double>(eqMidDb));
    high.setShelf(sampleRate, params::kEqHighFreqHz, params::kEqShelfQ, static_cast<double>(eqHighDb), true);
    lp.setLowpass(sampleRate, static_cast<double>(lpfHz), 0.70710678);
}

double Processor::TailEqModel::magnitudeAt(double freqHz) const noexcept
{
    return hp.magnitudeAt(freqHz, sampleRate)
         * low.magnitudeAt(freqHz, sampleRate)
         * mid.magnitudeAt(freqHz, sampleRate)
         * high.magnitudeAt(freqHz, sampleRate)
         * lp.magnitudeAt(freqHz, sampleRate);
}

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
            const bool   autoNorm = owner.reqIrAutoNorm.load(std::memory_order_relaxed);
            const float  startPct = owner.reqIrStart.load(std::memory_order_relaxed);
            const float  trimPct  = owner.reqIrTrim.load(std::memory_order_relaxed);
            const float  attackMs = owner.reqIrAttack.load(std::memory_order_relaxed);
            const float  stretch  = owner.reqIrStretch.load(std::memory_order_relaxed);
            const float  decay    = owner.reqDecay.load(std::memory_order_relaxed);
            const float  decayLo  = owner.reqDecayLow.load(std::memory_order_relaxed);
            const float  decayHi  = owner.reqDecayHigh.load(std::memory_order_relaxed);
            const float  erSpMs   = owner.reqErSplitMs.load(std::memory_order_relaxed);
            const float  erGnDb   = owner.reqErGainDb.load(std::memory_order_relaxed);
            const float  ltGnDb   = owner.reqLateGainDb.load(std::memory_order_relaxed);
            const bool   rev      = owner.reqReverse.load(std::memory_order_relaxed);
            const double targetSr = owner.reqSampleRate.load(std::memory_order_relaxed);

            owner.rebuildAndLoadIr(bank, bankB, blend, autoNorm, startPct, trimPct, attackMs,
                                   stretch, decay, decayLo, decayHi, erSpMs, erGnDb, ltGnDb,
                                   rev, targetSr);
        }
    }
}

void Processor::stopWorkerSafely()
{
    if (workerThread.isThreadRunning())
    {
        workerThread.signalThreadShouldExit();
        irWakeEvent.signal();
        workerThread.stopThread(5000);
    }
}

Processor::Processor()
    : workerThread(*this)
{
    for (auto& w : irWaveform)
        w.store(0.0f, std::memory_order_relaxed);
    workerThread.startThread(juce::Thread::Priority::normal);
}

Processor::~Processor()
{
    stopWorkerSafely();
}

void Processor::prepare(double sampleRate, int maxBlockSize)
{
    // Stop background IR worker BEFORE mutating convL/convR (fixes P0 data race with loadImpulseResponse!)
    stopWorkerSafely();

    sr = std::max(8000.0, sampleRate);
    maxBlock = std::max(16, maxBlockSize);
    reqSampleRate.store(sr, std::memory_order_relaxed);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sr;
    spec.maximumBlockSize = static_cast<juce::uint32>(maxBlock);
    spec.numChannels = 2;

    convL.prepare(spec);
    convR.prepare(spec);
    const int lat = static_cast<int>(std::max(convL.getLatency(), convR.getLatency()));
    reportedLatencySamples.store(lat, std::memory_order_release);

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
    modPhase2L = 0.13;
    modPhase2R = 0.67;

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
    lastToneHpf = -1.0f;
    lastToneLpf = -1.0f;
    lastToneLow = -999.0f;
    lastToneMid = -999.0f;
    lastToneHigh = -999.0f;

    smoothMix.reset(sr, 0.015);
    smoothWidth.reset(sr, 0.015);
    smoothOutGain.reset(sr, 0.015);
    smoothPreDelaySamp.reset(sr, 0.025);
    smoothTailMod.reset(sr, 0.020);
    smoothDuck.reset(sr, 0.020);
    smoothPower.reset(sr, 0.015);
    smoothKillDry.reset(sr, 0.015);
    firstBlockAfterPrepare = true;

    lastIrBank = -1;
    lastIrBankB = -1;
    forceRebuild.store(true, std::memory_order_release);
    irDirty.store(true, std::memory_order_release);

    workerThread.startThread(juce::Thread::Priority::normal);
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
    modPhase2L = 0.13;
    modPhase2R = 0.67;
    duckEnv = 0.0;
    firstBlockAfterPrepare = true;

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

    // Preserve 4-channel True Stereo (LL, LR, RL, RR), auto-pair *_L/*_R True Stereo files, or ensure stereo (2-ch)
    juce::AudioBuffer<float> formatted;
    juce::String pairedDisplayName = file.getFileNameWithoutExtension();
    if (fileCh >= 4)
    {
        formatted.setSize(4, numSamples);
        for (int ch = 0; ch < 4; ++ch)
            formatted.copyFrom(ch, 0, loaded, ch, 0, numSamples);
    }
    else
    {
        // Check for matching True Stereo pair (*_L.wav + *_R.wav, *-L + *-R, * L + * R)
        bool pairedTrueStereo = false;
        if (fileCh == 2)
        {
            const juce::String stem = file.getFileNameWithoutExtension();
            const juce::String ext  = file.getFileExtension();
            juce::String rStem;
            if (stem.endsWithIgnoreCase("_L"))
                rStem = stem.dropLastCharacters(2) + (stem.endsWith("_l") ? "_r" : "_R");
            else if (stem.endsWithIgnoreCase("-L"))
                rStem = stem.dropLastCharacters(2) + (stem.endsWith("-l") ? "-r" : "-R");
            else if (stem.endsWithIgnoreCase(" L"))
                rStem = stem.dropLastCharacters(2) + (stem.endsWith(" l") ? " r" : " R");

            if (rStem.isNotEmpty())
            {
                const juce::File sibR = file.getParentDirectory().getChildFile(rStem + ext);
                if (sibR.existsAsFile())
                {
                    std::unique_ptr<juce::AudioFormatReader> readerR(mgr.createReaderFor(sibR));
                    if (readerR && readerR->numChannels >= 2
                        && std::abs(readerR->sampleRate - reader->sampleRate) < 1.0)
                    {
                        const int nR = static_cast<int>(std::min<juce::int64>(readerR->lengthInSamples,
                                                                              static_cast<juce::int64>(readerR->sampleRate * 12.0)));
                        if (nR > 4)
                        {
                            juce::AudioBuffer<float> loadedR(static_cast<int>(readerR->numChannels), nR);
                            if (readerR->read(&loadedR, 0, nR, 0, true, true))
                            {
                                const int maxN = std::max(numSamples, nR);
                                formatted.setSize(4, maxN);
                                formatted.clear();
                                formatted.copyFrom(0, 0, loaded,  0, 0, numSamples); // LL
                                formatted.copyFrom(1, 0, loaded,  1, 0, numSamples); // LR
                                formatted.copyFrom(2, 0, loadedR, 0, 0, nR);         // RL
                                formatted.copyFrom(3, 0, loadedR, 1, 0, nR);         // RR
                                pairedDisplayName = stem.dropLastCharacters(2) + " [TS]";
                                pairedTrueStereo = true;
                            }
                        }
                    }
                }
            }
        }

        if (!pairedTrueStereo)
        {
            formatted.setSize(2, numSamples);
            formatted.copyFrom(0, 0, loaded, 0, 0, numSamples);
            formatted.copyFrom(1, 0, loaded, fileCh > 1 ? 1 : 0, 0, numSamples);
        }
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
        slot.displayName = pairedDisplayName;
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

bool Processor::loadTrueStereoIrPair(const juce::File& fileL, const juce::File& fileR, juce::String& errorOut, bool slotB)
{
    if (!fileL.existsAsFile() || !fileR.existsAsFile())
    {
        errorOut = "Both L and R True Stereo IR files must exist.";
        return false;
    }

    juce::AudioFormatManager mgr;
    mgr.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rL(mgr.createReaderFor(fileL));
    std::unique_ptr<juce::AudioFormatReader> rR(mgr.createReaderFor(fileR));
    if (!rL || !rR)
    {
        errorOut = "Unsupported audio format in True Stereo pair.";
        return false;
    }

    const int nL = static_cast<int>(std::min<juce::int64>(rL->lengthInSamples, static_cast<juce::int64>(rL->sampleRate * 12.0)));
    const int nR = static_cast<int>(std::min<juce::int64>(rR->lengthInSamples, static_cast<juce::int64>(rR->sampleRate * 12.0)));
    if (nL <= 4 || nR <= 4)
    {
        errorOut = "Empty IR in True Stereo pair.";
        return false;
    }

    juce::AudioBuffer<float> bufL(std::max(1, static_cast<int>(rL->numChannels)), nL);
    juce::AudioBuffer<float> bufR(std::max(1, static_cast<int>(rR->numChannels)), nR);
    if (!rL->read(&bufL, 0, nL, 0, true, true) || !rR->read(&bufR, 0, nR, 0, true, true))
    {
        errorOut = "Failed to read True Stereo pair audio.";
        return false;
    }

    const int maxN = std::max(nL, nR);
    juce::AudioBuffer<float> ir4(4, maxN);
    ir4.clear();
    ir4.copyFrom(0, 0, bufL, 0, 0, nL);
    ir4.copyFrom(1, 0, bufL, bufL.getNumChannels() > 1 ? 1 : 0, 0, nL);
    ir4.copyFrom(2, 0, bufR, 0, 0, nR);
    ir4.copyFrom(3, 0, bufR, bufR.getNumChannels() > 1 ? 1 : 0, 0, nR);

    return loadCustomIrBuffer(ir4, rL->sampleRate, fileL.getFileNameWithoutExtension() + " [TS]", slotB);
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

// Anti-aliased Blackman-windowed sinc resampler (eliminates Hermite aliasing on downsampling & time-stretch)
juce::AudioBuffer<float> Processor::resampleBufferAntiAliased(const juce::AudioBuffer<float>& src,
                                                              double srcSr, double dstSr) const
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

    const double cutoff = std::min(1.0, ratio) * 0.92;
    const int baseHalfWidth = 8;
    const int halfWidth = (ratio < 1.0)
        ? std::min(32, static_cast<int>(std::ceil(static_cast<double>(baseHalfWidth) / std::max(0.25, ratio))))
        : baseHalfWidth;
    const double invHalfWidth = 1.0 / static_cast<double>(halfWidth);

    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* s = src.getReadPointer(ch);
        float* d = out.getWritePointer(ch);
        for (int i = 0; i < dstLen; ++i)
        {
            if ((i & 4095) == 0 && workerThread.threadShouldExit())
                return out;

            const double pos = static_cast<double>(i) / ratio;
            const int center = static_cast<int>(std::floor(pos));
            const int kMin = std::max(0, center - halfWidth + 1);
            const int kMax = std::min(srcLen - 1, center + halfWidth);

            double acc = 0.0;
            double wSum = 0.0;
            for (int k = kMin; k <= kMax; ++k)
            {
                const double x = pos - static_cast<double>(k);
                const double ax = std::abs(x);
                if (ax >= static_cast<double>(halfWidth))
                    continue;
                const double u = ax * invHalfWidth;
                // Blackman window
                const double win = 0.42 + 0.50 * std::cos(nbundle::dsp::kPi * u)
                                 + 0.08 * std::cos(nbundle::dsp::kTwoPi * u);
                const double pix = nbundle::dsp::kPi * cutoff * x;
                const double sinc = (std::abs(pix) < 1.0e-7) ? 1.0 : (std::sin(pix) / pix);
                const double w = win * sinc * cutoff;
                acc += static_cast<double>(s[k]) * w;
                wSum += w;
            }
            d[i] = (std::abs(wSum) > 1.0e-9) ? static_cast<float>(acc / wSum) : 0.0f;
        }
    }
    return out;
}

juce::AudioBuffer<float> Processor::generateBuiltInIr(int irBank, double sampleRate) const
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
    const bool makeTrueStereo = (irBank == 0 || irBank == 1 || irBank == 2); // Studio Room, Concert Hall, EMT Plate -> 4-ch True Stereo!
    juce::AudioBuffer<float> ir(makeTrueStereo ? 4 : 2, n);
    ir.clear();

    auto* L  = ir.getWritePointer(0); // LL (or L)
    auto* R  = ir.getWritePointer(makeTrueStereo ? 3 : 1); // RR (or R)
    auto* LR = makeTrueStereo ? ir.getWritePointer(1) : nullptr;
    auto* RL = makeTrueStereo ? ir.getWritePointer(2) : nullptr;

    uint64_t sL = 0x9e3779b97f4a7c15ULL ^ static_cast<uint64_t>(104729 + irBank * 7919);
    uint64_t sR = 0xbf58476d1ce4e5b9ULL ^ static_cast<uint64_t>(314159 + irBank * 6271);
    uint64_t sX = 0x94d049bb133111ebULL ^ static_cast<uint64_t>(524287 + irBank * 4999);
    auto nextUni = [](uint64_t& st) noexcept -> double
    {
        st ^= st << 13; st ^= st >> 7; st ^= st << 17;
        return static_cast<double>(static_cast<int64_t>(st) >> 11) * (1.0 / 4503599627370496.0);
    };

    if (irBank <= 3 || irBank == 7)
    {
        // Reverb & Spatial IRs (Room, Hall, Plate = True Stereo 4-ch; Spring & Reverse = Stereo 2-ch)
        nbundle::dsp::Biquad64 lpL, lpR, hpL, hpR, lpLR, lpRL, hpLR, hpRL;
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
        lpLR.setLowpass(fs, lpFreq * 0.88, 0.707);
        lpRL.setLowpass(fs, lpFreq * 0.88, 0.707);
        hpLR.setHighpass(fs, hpFreq * 1.10, 0.707);
        hpRL.setHighpass(fs, hpFreq * 1.10, 0.707);

        // Directional True Stereo Early Reflections for Room & Hall (ipsilateral arrives earlier than contralateral!)
        if (irBank == 0 || irBank == 1)
        {
            const int numEarly = (irBank == 0) ? 14 : 22;
            const double maxEarlyMs = (irBank == 0) ? 38.0 : 85.0;
            for (int e = 0; e < numEarly; ++e)
            {
                const double tMs = 3.5 + (maxEarlyMs - 3.5) * (static_cast<double>(e) / numEarly);
                const int idxL = std::clamp(static_cast<int>(tMs * 0.001 * fs), 1, n - 1);
                const int idxR = std::clamp(idxL + static_cast<int>((nextUni(sR) * 3.0) * 0.001 * fs), 1, n - 1);
                const float amp = static_cast<float>(0.55 * std::exp(-tMs * 0.025) * (e % 2 == 0 ? 1.0 : -0.85));
                L[idxL] += amp;
                R[idxR] += amp * 0.94f;
                if (makeTrueStereo)
                {
                    // Contralateral wall reflection arrives 4..11 ms later with natural air absorption
                    const int crossLag = static_cast<int>((4.0 + 7.0 * (static_cast<double>(e) / numEarly)) * 0.001 * fs);
                    const int idxLR = std::clamp(idxL + crossLag, 1, n - 1);
                    const int idxRL = std::clamp(idxR + crossLag, 1, n - 1);
                    LR[idxLR] += amp * 0.52f;
                    RL[idxRL] -= amp * 0.50f;
                }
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
            if ((i & 8191) == 0 && (workerThread.threadShouldExit() || irDirty.load(std::memory_order_relaxed)))
                return ir;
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

            double nL = nextUni(sL);
            double nR = nextUni(sR);

            if (irBank == 3)
            {
                const double chirp = std::sin(nbundle::dsp::kTwoPi * (140.0 + 480.0 * std::exp(-8.0 * t)) * t) * std::exp(-6.0 * t);
                nL = 0.55 * nL + 1.8 * springRes1L.process(nL) + 1.2 * springRes2L.process(nL) + 0.35 * chirp;
                nR = 0.55 * nR + 1.8 * springRes1R.process(nR) + 1.2 * springRes2R.process(nR) - 0.32 * chirp;
            }

            double fL = hpL.process(lpL.process(nL));
            double fR = hpR.process(lpR.process(nR));

            if (makeTrueStereo)
            {
                const double nLR = hpLR.process(lpLR.process(nextUni(sX)));
                const double nRL = hpRL.process(lpRL.process(nextUni(sX)));
                // Smooth bloom of contralateral late diffuse tail (natural True Stereo spatial bloom)
                const double crossEnv = env * std::min(1.0, t / 0.035) * (irBank == 2 ? 0.68 : 0.62);
                L[i]  += static_cast<float>(fL * env);
                R[i]  += static_cast<float>(fR * env);
                LR[i] += static_cast<float>(nLR * crossEnv);
                RL[i] += static_cast<float>(nRL * crossEnv);
            }
            else
            {
                const double cross = 0.08;
                L[i] += static_cast<float>((fL + cross * fR) * env);
                R[i] += static_cast<float>((fR + cross * fL) * env);
            }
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
                excite += 0.012 * nextUni(sL) * std::exp(-static_cast<double>(i) / (0.008 * fs));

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
    for (int ch = 0; ch < ir.getNumChannels(); ++ch)
        for (int i = 0; i < n; ++i)
            maxPeak = std::max(maxPeak, std::abs(ir.getSample(ch, i)));

    if (maxPeak > 1.0e-6f)
        ir.applyGain(0.85f / maxPeak);

    return ir;
}

void Processor::rebuildAndLoadIr(int irBank, int irBankB, float irBlendPct, bool irAutoNorm,
                                 float startPct, float trimPct, float attackMs,
                                 float stretchFactor, float decayPct, float decayLowPct, float decayHighPct,
                                 float erSplitValMs, float erGainValDb, float lateGainValDb,
                                 bool reverseIr, double targetSr)
{
    if (workerThread.threadShouldExit())
        return;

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
        if (workerThread.threadShouldExit()) return;
        auto irB = fetchSlot(true, irBankB, srB);
        if (workerThread.threadShouldExit()) return;

        // Align both slots to targetSr via anti-aliased windowed-sinc resampling if needed
        if (std::abs(srA - fs) >= 1.0)
            irA = resampleBufferAntiAliased(irA, srA, fs);
        if (workerThread.threadShouldExit()) return;
        if (std::abs(srB - fs) >= 1.0)
            irB = resampleBufferAntiAliased(irB, srB, fs);
        if (workerThread.threadShouldExit()) return;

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

    if (workerThread.threadShouldExit())
        return;

    // Resample custom IR to target sample rate using anti-aliased windowed-sinc before stretching
    if (std::abs(irSr - fs) >= 1.0)
    {
        baseIr = resampleBufferAntiAliased(baseIr, irSr, fs);
        irSr = fs;
        if (workerThread.threadShouldExit())
            return;
    }

    // Apply IR time stretch (0.5x .. 2.0x) using anti-aliased windowed-sinc resampling (eliminates compression aliasing!)
    const int irChannels = (baseIr.getNumChannels() >= 4) ? 4 : 2;
    const float stretch = std::clamp(stretchFactor, 0.5f, 2.0f);
    if (std::abs(stretch - 1.0f) > 0.005f)
    {
        baseIr = resampleBufferAntiAliased(baseIr, irSr, irSr * static_cast<double>(stretch));
        if (workerThread.threadShouldExit())
            return;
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

    // 3-Band Frequency-Dependent IR Decay Shaping (Altiverb / Seventh Heaven style, zero real-time CPU overhead!)
    const float dLowFrac  = std::clamp(decayLowPct  * 0.01f, 0.10f, 2.0f);
    const float dHighFrac = std::clamp(decayHighPct * 0.01f, 0.10f, 2.0f);
    if (std::abs(dLowFrac - 1.0f) > 0.01f || std::abs(dHighFrac - 1.0f) > 0.01f)
    {
        const double loCoeff = (dLowFrac  < 1.0f) ? -(1.0 - static_cast<double>(dLowFrac))  * 14.0 : (static_cast<double>(dLowFrac)  - 1.0) * 2.2;
        const double hiCoeff = (dHighFrac < 1.0f) ? -(1.0 - static_cast<double>(dHighFrac)) * 14.0 : (static_cast<double>(dHighFrac) - 1.0) * 2.2;
        const double invLen  = 1.0 / static_cast<double>(std::max(1, trimmedSamples - 1));
        for (int ch = 0; ch < irChannels; ++ch)
        {
            if (workerThread.threadShouldExit() || irDirty.load(std::memory_order_relaxed))
                return;
            nbundle::dsp::LinkwitzRiley3Band irSplit;
            irSplit.setCrossovers(irSr, 280.0, 3200.0);
            float* ptr = shaped.getWritePointer(ch);
            for (int i = 0; i < trimmedSamples; ++i)
            {
                double lo = 0.0, mid = 0.0, hi = 0.0;
                irSplit.process(static_cast<double>(ptr[i]), lo, mid, hi);
                const double norm = static_cast<double>(i) * invLen;
                const double gLo = std::clamp(std::exp(loCoeff * norm), 0.0, 4.0);
                const double gHi = std::clamp(std::exp(hiCoeff * norm), 0.0, 4.0);
                ptr[i] = static_cast<float>(lo * gLo + mid + hi * gHi);
            }
        }
    }

    // Independent Early Reflections vs Late Tail Split & Gain Shaping (raised-cosine 10 ms crossover)
    const float erDb   = (std::abs(erGainValDb) > 0.05f) ? erGainValDb : erGainDb.load(std::memory_order_relaxed);
    const float lateDb = (std::abs(lateGainValDb) > 0.05f) ? lateGainValDb : lateGainDb.load(std::memory_order_relaxed);
    const float effSplitMs = (erSplitValMs >= 15.0f) ? erSplitValMs : erSplitMs.load(std::memory_order_relaxed);
    if (std::abs(erDb) > 0.05f || std::abs(lateDb) > 0.05f)
    {
        const float gEr   = static_cast<float>(nbundle::dsp::dbToLin(static_cast<double>(erDb)));
        const float gLate = static_cast<float>(nbundle::dsp::dbToLin(static_cast<double>(lateDb)));
        const int splitCenter = std::clamp(static_cast<int>(std::lround(effSplitMs * 0.001 * irSr)),
                                           16, std::max(16, trimmedSamples - 16));
        const int halfXfade = std::max(8, static_cast<int>(std::lround(0.005 * irSr)));
        for (int i = 0; i < trimmedSamples; ++i)
        {
            float g = gEr;
            if (i >= splitCenter + halfXfade)
                g = gLate;
            else if (i > splitCenter - halfXfade)
            {
                const float t = static_cast<float>(i - (splitCenter - halfXfade)) / static_cast<float>(2 * halfXfade);
                const float w = 0.5f - 0.5f * std::cos(static_cast<float>(nbundle::dsp::kPi) * t);
                g = gEr + w * (gLate - gEr);
            }
            for (int ch = 0; ch < irChannels; ++ch)
                shaped.setSample(ch, i, shaped.getSample(ch, i) * g);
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

        for (size_t p = 0; p < kWaveformPoints; ++p)
            irWaveform[p].store(wf[p], std::memory_order_relaxed);
    }

    if (workerThread.threadShouldExit() || irDirty.load(std::memory_order_relaxed))
        return;

    activeIrLengthMs.store(static_cast<float>(trimmedSamples * 1000.0 / irSr), std::memory_order_relaxed);

    // Compute K-weighted perceptual LUFS trim clamped strictly to +/- 24 dB ([0.0625, 16.0])
    // and bake normalization directly into the prepared IR buffer before atomic swap (ZERO async volume jumps!)
    auto computeClampedKWeightTrim = [&](const juce::AudioBuffer<float>& buf, double bufSr) -> float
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
                if ((i & 8191) == 0 && workerThread.threadShouldExit())
                    return 1.0f;
                const double y = kw.process(static_cast<double>(ptr[i]));
                kEnergyTotal += y * y;
            }
        }
        const double meanKEnergy = kEnergyTotal * 0.5;
        const double kRms = std::sqrt(std::max(0.0, meanKEnergy));
        if (kRms <= 1.0e-7)
            return 1.0f;
        // Sensible +/-24 dB perceptual trim range (0.0625 .. 16.0)
        return static_cast<float>(std::clamp(0.125 / kRms, 0.0625, 16.0));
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
        if (meanChannelEnergy > 1.0e-10)
        {
            const float normGain = static_cast<float>((0.125 / std::sqrt(2.0)) / std::sqrt(meanChannelEnergy));
            shaped.applyGain(normGain);
        }

        if (irAutoNorm)
        {
            const float kTrim = computeClampedKWeightTrim(shaped, irSr);
            if (workerThread.threadShouldExit())
                return;
            shaped.applyGain(kTrim);
        }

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
        if (irAutoNorm)
        {
            double maxSumSq = 0.0;
            for (int ch = 0; ch < 2; ++ch)
            {
                double chSumSq = 0.0;
                const float* ptr = shaped.getReadPointer(ch);
                for (int i = 0; i < trimmedSamples; ++i)
                    chSumSq += static_cast<double>(ptr[i]) * static_cast<double>(ptr[i]);
                maxSumSq = std::max(maxSumSq, chSumSq);
            }
            // Energy-normalize non-silent IRs (> -100 dB) to nominal 0.125 reference,
            // then bake clamped +/-24 dB K-weighted LUFS trim directly into the IR before swap!
            if (maxSumSq > 1.0e-10)
            {
                shaped.applyGain(static_cast<float>(0.125 / std::sqrt(maxSumSq)));
                const float kTrim = computeClampedKWeightTrim(shaped, irSr);
                if (workerThread.threadShouldExit())
                    return;
                shaped.applyGain(kTrim);
            }

            convL.loadImpulseResponse(std::move(shaped), irSr,
                                      juce::dsp::Convolution::Stereo::yes,
                                      juce::dsp::Convolution::Trim::no,
                                      juce::dsp::Convolution::Normalise::no);
        }
        else
        {
            convL.loadImpulseResponse(std::move(shaped), irSr,
                                      juce::dsp::Convolution::Stereo::yes,
                                      juce::dsp::Convolution::Trim::no,
                                      juce::dsp::Convolution::Normalise::yes);
        }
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

    cachedParams.ensureBound(apvts);

    const bool  power        = cachedParams.power.loadBool();
    const int   irBank       = cachedParams.irBank.loadInt();
    const int   irBankB      = cachedParams.irBankB.loadInt();
    const float irBlend      = cachedParams.irBlend.load();
    const bool  irAutoNorm   = cachedParams.irAutoNorm.loadBool();
    const float preDelayMs   = cachedParams.preDelay.load();
    const bool  preDelaySync = cachedParams.preDelaySync.loadBool();
    const int   preDelayDiv  = std::clamp(cachedParams.preDelayDiv.loadInt(), 0, params::kPreDelayDivCount - 1);
    const float irStart      = cachedParams.irStart.load();
    const float irTrim       = cachedParams.irTrim.load();
    const float irAttack     = cachedParams.irAttack.load();
    const float irStretch    = cachedParams.irStretch.load();
    const float decay        = cachedParams.decay.load();
    const float decayLow     = cachedParams.decayLow.load();
    const float decayHigh    = cachedParams.decayHigh.load();
    const float erSplitP     = cachedParams.erSplitMs.load();
    const float erGainP      = cachedParams.erGainDb.load();
    const float lateGainP    = cachedParams.lateGainDb.load();
    const bool  reverseIr    = cachedParams.reverse.loadBool();
    const float hpfHz        = cachedParams.hpf.load();
    const float eqLowDb      = cachedParams.eqLowGain.load();
    const float eqMidDb      = cachedParams.eqMidGain.load();
    const float eqHighDb     = cachedParams.eqHighGain.load();
    const float lpfHz        = cachedParams.lpf.load();
    const float widthPct     = cachedParams.width.load();
    const float tailModPct   = cachedParams.tailMod.load();
    const float duckPct      = cachedParams.duck.load();
    const bool  extSc        = cachedParams.extSc.loadBool();
    const float mixPct       = cachedParams.mix.load();
    const bool  killDry      = cachedParams.killDry.loadBool();
    const float outDb        = cachedParams.output.load();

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
                          || (irAutoNorm != lastIrAutoNorm)
                          || std::abs(irStart - lastIrStart) > 0.25f
                          || std::abs(irTrim - lastIrTrim) > 0.25f
                          || std::abs(irAttack - lastIrAttack) > 0.25f
                          || std::abs(irStretch - lastIrStretch) > 0.005f
                          || std::abs(decay - lastDecay) > 0.25f
                          || std::abs(decayLow - lastDecayLow) > 0.25f
                          || std::abs(decayHigh - lastDecayHigh) > 0.25f
                          || std::abs(erSplitP - lastErSplitMs) > 0.25f
                          || std::abs(erGainP - lastErGainDb) > 0.05f
                          || std::abs(lateGainP - lastLateGainDb) > 0.05f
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
        lastIrAutoNorm = irAutoNorm;
        lastIrStart = irStart;
        lastIrTrim = irTrim;
        lastIrAttack = irAttack;
        lastIrStretch = irStretch;
        lastDecay = decay;
        lastDecayLow = decayLow;
        lastDecayHigh = decayHigh;
        lastErSplitMs = erSplitP;
        lastErGainDb = erGainP;
        lastLateGainDb = lateGainP;
        lastReverse = reverseIr;
        lastCustomActive = curCustomActive;
        lastCustomBActive = curCustomBActive;
        lastCustomSerial = curCustomSerial;
        lastCustomBSerial = curCustomBSerial;

        reqIrBank.store(irBank, std::memory_order_relaxed);
        reqIrBankB.store(irBankB, std::memory_order_relaxed);
        reqIrBlend.store(irBlend, std::memory_order_relaxed);
        reqIrAutoNorm.store(irAutoNorm, std::memory_order_relaxed);
        reqIrStart.store(irStart, std::memory_order_relaxed);
        reqIrTrim.store(irTrim, std::memory_order_relaxed);
        reqIrAttack.store(irAttack, std::memory_order_relaxed);
        reqIrStretch.store(irStretch, std::memory_order_relaxed);
        reqDecay.store(decay, std::memory_order_relaxed);
        reqDecayLow.store(decayLow, std::memory_order_relaxed);
        reqDecayHigh.store(decayHigh, std::memory_order_relaxed);
        reqErSplitMs.store(erSplitP, std::memory_order_relaxed);
        reqErGainDb.store(erGainP, std::memory_order_relaxed);
        reqLateGainDb.store(lateGainP, std::memory_order_relaxed);
        reqReverse.store(reverseIr, std::memory_order_relaxed);
        reqSampleRate.store(sr, std::memory_order_relaxed);

        irDirty.store(true, std::memory_order_release);
        irWakeEvent.signal();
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

    const float targetMix = std::clamp(mixPct * 0.01f, 0.0f, 1.0f);
    const float targetWidth = std::clamp(widthPct * 0.01f, 0.0f, 2.0f);
    const float targetOutGain = static_cast<float>(nbundle::dsp::dbToLin(static_cast<double>(outDb)));
    const float targetPreDelaySamp = static_cast<float>(std::clamp(effPreDelayMs * 0.001 * sr,
                                                                   0.0,
                                                                   static_cast<double>(preDelayMaxSamples - 8)));
    const float targetTailMod = std::clamp(tailModPct * 0.01f, 0.0f, 1.0f);
    const float targetDuck = std::clamp(duckPct * 0.01f, 0.0f, 1.0f);
    const float targetPower = power ? 1.0f : 0.0f;
    const float targetKillDry = killDry ? 1.0f : 0.0f;

    if (firstBlockAfterPrepare)
    {
        firstBlockAfterPrepare = false;
        smoothMix.setCurrentAndTargetValue(targetMix);
        smoothWidth.setCurrentAndTargetValue(targetWidth);
        smoothOutGain.setCurrentAndTargetValue(targetOutGain);
        smoothPreDelaySamp.setCurrentAndTargetValue(targetPreDelaySamp);
        smoothTailMod.setCurrentAndTargetValue(targetTailMod);
        smoothDuck.setCurrentAndTargetValue(targetDuck);
        smoothPower.setCurrentAndTargetValue(targetPower);
        smoothKillDry.setCurrentAndTargetValue(targetKillDry);
    }
    else
    {
        smoothMix.setTargetValue(targetMix);
        smoothWidth.setTargetValue(targetWidth);
        smoothOutGain.setTargetValue(targetOutGain);
        smoothPreDelaySamp.setTargetValue(targetPreDelaySamp);
        smoothTailMod.setTargetValue(targetTailMod);
        smoothDuck.setTargetValue(targetDuck);
        smoothPower.setTargetValue(targetPower);
        smoothKillDry.setTargetValue(targetKillDry);
    }

    if (!power && smoothPower.getCurrentValue() <= 1.0e-5f)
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

    // Update tone filters (HPF, 3-band Tail EQ, LPF) ONLY when parameters change
    if (std::abs(hpfHz - lastToneHpf) > 0.1f)
    {
        for (auto& f : hpfFilter) f.setHighpass(sr, static_cast<double>(hpfHz), 0.70710678);
        lastToneHpf = hpfHz;
    }
    if (std::abs(eqLowDb - lastToneLow) > 0.01f)
    {
        for (auto& f : eqLowFilter) f.setShelf(sr, params::kEqLowFreqHz, params::kEqShelfQ, static_cast<double>(eqLowDb), false);
        lastToneLow = eqLowDb;
    }
    if (std::abs(eqMidDb - lastToneMid) > 0.01f)
    {
        for (auto& f : eqMidFilter) f.setPeak(sr, params::kEqMidFreqHz, params::kEqMidQ, static_cast<double>(eqMidDb));
        lastToneMid = eqMidDb;
    }
    if (std::abs(eqHighDb - lastToneHigh) > 0.01f)
    {
        for (auto& f : eqHighFilter) f.setShelf(sr, params::kEqHighFreqHz, params::kEqShelfQ, static_cast<double>(eqHighDb), true);
        lastToneHigh = eqHighDb;
    }
    if (std::abs(lpfHz - lastToneLpf) > 0.5f)
    {
        for (auto& f : lpfFilter) f.setLowpass(sr, static_cast<double>(lpfHz), 0.70710678);
        lastToneLpf = lpfHz;
    }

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
            const float pwr = smoothPower.getNextValue();
            const float kd = smoothKillDry.getNextValue();

            // Write convolved wet to pre-delay ring buffer
            preDelayBufL[static_cast<size_t>(preDelayWritePos)] = wetL[i];
            preDelayBufR[static_cast<size_t>(preDelayWritePos)] = wetR[i];

            double delL = static_cast<double>(wetL[i]);
            double delR = static_cast<double>(wetR[i]);
            if (pdSamp > 0.01f)
            {
                delL = readDelayHermite(preDelayBufL, preDelayMaxSamples, preDelayWritePos, static_cast<double>(pdSamp));
                delR = readDelayHermite(preDelayBufR, preDelayMaxSamples, preDelayWritePos, static_cast<double>(pdSamp));
            }
            preDelayWritePos = (preDelayWritePos + 1) % preDelayMaxSamples;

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

            // Coherent Series Stereo Tail Modulation (100% wet modulated delay with dual incommensurate LFOs -> ZERO 6 ms comb filter!)
            modBufL[static_cast<size_t>(modWritePos)] = static_cast<float>(fL);
            modBufR[static_cast<size_t>(modWritePos)] = static_cast<float>(fR);
            if (tailMod > 0.0005f)
            {
                const double lfoHz = 0.42 + 0.68 * static_cast<double>(tailMod);
                const double phaseInc1 = lfoHz / sr;
                const double phaseInc2 = (lfoHz * 0.6180339) / sr;
                modPhaseL  += phaseInc1; if (modPhaseL  >= 1.0) modPhaseL  -= 1.0;
                modPhaseR  += phaseInc1; if (modPhaseR  >= 1.0) modPhaseR  -= 1.0;
                modPhase2L += phaseInc2; if (modPhase2L >= 1.0) modPhase2L -= 1.0;
                modPhase2R += phaseInc2; if (modPhase2R >= 1.0) modPhase2R -= 1.0;

                const double oscL = 0.72 * std::sin(nbundle::dsp::kTwoPi * modPhaseL)
                                  + 0.28 * std::sin(nbundle::dsp::kTwoPi * modPhase2L);
                const double oscR = 0.72 * std::sin(nbundle::dsp::kTwoPi * modPhaseR)
                                  + 0.28 * std::sin(nbundle::dsp::kTwoPi * modPhase2R);
                const double modAmount = static_cast<double>(tailMod);
                const double delSampL = std::max(0.0, (2.6 * modAmount + 2.1 * modAmount * oscL) * 0.001 * sr);
                const double delSampR = std::max(0.0, (2.6 * modAmount + 2.1 * modAmount * oscR) * 0.001 * sr);

                fL = readDelayHermite(modBufL, modMaxSamples, modWritePos, delSampL);
                fR = readDelayHermite(modBufR, modMaxSamples, modWritePos, delSampR);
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

            const float dryGain = (1.0f - kd) * (1.0f - mix);
            const float wetGain = kd + (1.0f - kd) * mix;
            const float procL = (dryL[i] * dryGain + wL * wetGain) * outGain;
            const float procR = (dryR[i] * dryGain + wR * wetGain) * outGain;
            const float finalL = dryL[i] + pwr * (procL - dryL[i]);
            const float finalR = dryR[i] + pwr * (procR - dryR[i]);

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
    std::array<float, kWaveformPoints> out {};
    for (size_t i = 0; i < kWaveformPoints; ++i)
        out[i] = irWaveform[i].load(std::memory_order_relaxed);
    return out;
}

double Processor::getColorEqMagnitude(double freqHz, float hpfHz, float lpfHz,
                                      float eqLowDb, float eqMidDb, float eqHighDb) const noexcept
{
    TailEqModel model;
    model.configure(sr, hpfHz, lpfHz, eqLowDb, eqMidDb, eqHighDb);
    return model.magnitudeAt(freqHz);
}
} // namespace NConv

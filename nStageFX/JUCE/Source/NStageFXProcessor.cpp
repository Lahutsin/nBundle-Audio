#include "NStageFXProcessor.h"
#include <algorithm>
#include <cmath>

namespace NStageFX
{
namespace
{
inline float evalHermite4(float ym1, float y0, float y1, float y2, float t) noexcept
{
    const float c0 = y0;
    const float c1 = 0.5f * (y1 - ym1);
    const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

inline float readDelayHermite(const std::vector<float>& buf, int writeIdx, double delaySamples) noexcept
{
    const int size = static_cast<int>(buf.size());
    if (size <= 4)
        return 0.0f;
    const double clamped = std::clamp(delaySamples, 2.0, static_cast<double>(size - 3));
    double rpos = static_cast<double>(writeIdx) - clamped;
    while (rpos < 0.0)
        rpos += static_cast<double>(size);
    const double fl = std::floor(rpos);
    const int i0  = static_cast<int>(fl) % size;
    const int im1 = (i0 - 1 + size) % size;
    const int i1  = (i0 + 1) % size;
    const int i2  = (i0 + 2) % size;
    const float frac = static_cast<float>(rpos - fl);
    return evalHermite4(buf[static_cast<size_t>(im1)],
                        buf[static_cast<size_t>(i0)],
                        buf[static_cast<size_t>(i1)],
                        buf[static_cast<size_t>(i2)], frac);
}

inline float readBufferHermite(const std::vector<float>& buf, double pos) noexcept
{
    const int size = static_cast<int>(buf.size());
    if (size <= 4)
        return 0.0f;
    double wrapped = std::fmod(pos, static_cast<double>(size));
    if (wrapped < 0.0)
        wrapped += static_cast<double>(size);
    const double fl = std::floor(wrapped);
    const int i0  = static_cast<int>(fl) % size;
    const int im1 = (i0 - 1 + size) % size;
    const int i1  = (i0 + 1) % size;
    const int i2  = (i0 + 2) % size;
    const float frac = static_cast<float>(wrapped - fl);
    return evalHermite4(buf[static_cast<size_t>(im1)],
                        buf[static_cast<size_t>(i0)],
                        buf[static_cast<size_t>(i1)],
                        buf[static_cast<size_t>(i2)], frac);
}

inline float readSampleHermite(const std::vector<float>& buf, double pos) noexcept
{
    const int len = static_cast<int>(buf.size());
    if (len <= 0)
        return 0.0f;
    if (len == 1)
        return buf[0];
    const double clamped = std::clamp(pos, 0.0, static_cast<double>(len - 1));
    const double fl = std::floor(clamped);
    const int i0  = static_cast<int>(fl);
    const int im1 = std::max(0, i0 - 1);
    const int i1  = std::min(len - 1, i0 + 1);
    const int i2  = std::min(len - 1, i0 + 2);
    const float frac = static_cast<float>(clamped - fl);
    return evalHermite4(buf[static_cast<size_t>(im1)],
                        buf[static_cast<size_t>(i0)],
                        buf[static_cast<size_t>(i1)],
                        buf[static_cast<size_t>(i2)], frac);
}

inline uint32_t packOverdubStep(const Processor::OverdubStepData& s) noexcept
{
    if (!s.active)
        return 0u;
    const uint32_t slotBits = static_cast<uint32_t>(std::clamp(s.slot, 0, 3)) & 0x3u;
    const uint32_t revBit   = s.reverse ? 1u : 0u;
    const int pitchTenths   = std::clamp(static_cast<int>(std::lround(s.pitchSt * 10.0f)), -240, 240);
    const uint32_t pBits    = static_cast<uint32_t>(pitchTenths + 256) & 0x3FFu;
    return 1u | (slotBits << 1) | (revBit << 3) | (pBits << 4);
}

inline Processor::OverdubStepData unpackOverdubStep(uint32_t packed) noexcept
{
    Processor::OverdubStepData s;
    if ((packed & 1u) == 0u)
        return s;
    s.active  = true;
    s.slot    = static_cast<int>((packed >> 1) & 0x3u);
    s.reverse = ((packed >> 3) & 1u) != 0u;
    const int pitchTenths = static_cast<int>((packed >> 4) & 0x3FFu) - 256;
    s.pitchSt = static_cast<float>(pitchTenths) * 0.1f;
    return s;
}
} // namespace

void Processor::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr = std::max(8000.0, sampleRate);
    maxDelaySamples = static_cast<int>(std::ceil(sr * 4.5));

    macroDelayL.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    macroDelayR.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    exitBufL.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    exitBufR.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    exitEchoL.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    exitEchoR.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    inRollL.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    inRollR.assign(static_cast<size_t>(maxDelaySamples), 0.0f);

    for (auto& b : bandBuffers)
        b.prepare(maxDelaySamples);

    macroReverb.prepare(sr);
    synthesizeFactoryDrums(sr);

    // Phase-coherent 3-band Linkwitz-Riley 4th-order crossover (250 Hz & 2800 Hz, with allpass match)
    crossoverL.setCrossovers(sr, 250.0, 2800.0);
    crossoverR.setCrossovers(sr, 250.0, 2800.0);

    // Mono Sub 120 Hz side-channel HPF
    constexpr double kButterQ = 0.70710678;
    monoSubSideHpf1.setHighpass(sr, 120.0, kButterQ);
    monoSubSideHpf2.setHighpass(sr, 120.0, kButterQ);

    smInGain.prepare(sr, 12.0, 1.0);
    smOutGain.prepare(sr, 12.0, 1.0);
    smMix.prepare(sr, 12.0, 1.0);
    smMacroAmt.prepare(sr, 15.0, 0.0);
    smMacroSub1.prepare(sr, 18.0, 0.5);
    smMacroSub2.prepare(sr, 18.0, 0.5);
    smBandLow.prepare(sr, 12.0, 0.0);
    smBandMid.prepare(sr, 12.0, 0.0);
    smBandHigh.prepare(sr, 12.0, 0.0);
    smBandSub.prepare(sr, 15.0, 0.5);
    smPadLevel.prepare(sr, 12.0, 0.8);
    smFxDuck.prepare(sr, 15.0, 0.25);
    smBuildWidth.prepare(sr, 18.0, 0.35);

    reset();
}

void Processor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    boundState = &apvts;
    pPower.bind(apvts,         params::kPower,         1.0f);
    pQuantize.bind(apvts,      params::kQuantize,      1.0f);
    pBpmSync.bind(apvts,       params::kBpmSync,       1.0f);
    pManualBpm.bind(apvts,     params::kManualBpm,     128.0f);
    pInputGain.bind(apvts,     params::kInputGain,     0.0f);
    pOutputGain.bind(apvts,    params::kOutputGain,    0.0f);
    pMix.bind(apvts,           params::kMix,           100.0f);
    pMonoSub.bind(apvts,       params::kMonoSub,       1.0f);
    pBuildWidth.bind(apvts,    params::kBuildWidth,    35.0f);
    pFxDuck.bind(apvts,        params::kFxDuck,        25.0f);
    pFxDuckMode.bind(apvts,    params::kFxDuckMode,    0.0f);
    pMacroOn.bind(apvts,       params::kMacroOn,       1.0f);
    pMacroMode.bind(apvts,     params::kMacroMode,     3.0f);
    pMacroAmount.bind(apvts,   params::kMacroAmount,   0.0f);
    pMacroSub1.bind(apvts,     params::kMacroSub1,     50.0f);
    pMacroSub2.bind(apvts,     params::kMacroSub2,     50.0f);
    pMacroFreeze.bind(apvts,   params::kMacroFreeze,   0.0f);
    pRampTrigger.bind(apvts,   params::kRampTrigger,   0.0f);
    pRampBars.bind(apvts,      params::kRampBars,      1.0f);
    pRampCurve.bind(apvts,     params::kRampCurve,     1.0f);
    pRampAutoDrop.bind(apvts,  params::kRampAutoDrop,  1.0f);
    pRampPadRoll.bind(apvts,   params::kRampPadRoll,   1.0f);
    pBandOn.bind(apvts,        params::kBandOn,        1.0f);
    pBandMode.bind(apvts,      params::kBandMode,      0.0f);
    pBandLow.bind(apvts,       params::kBandLow,       0.0f);
    pBandMid.bind(apvts,       params::kBandMid,       0.0f);
    pBandHigh.bind(apvts,      params::kBandHigh,      0.0f);
    pBandSub.bind(apvts,       params::kBandSub,       50.0f);
    pPadSlot.bind(apvts,       params::kPadSlot,       1.0f);
    pPadActive.bind(apvts,     params::kPadActive,     0.0f);
    pPadPos.bind(apvts,        params::kPadPos,        55.0f);
    pPadPitch.bind(apvts,      params::kPadPitch,      0.0f);
    pPadDecay.bind(apvts,      params::kPadDecay,      100.0f);
    pPadTone.bind(apvts,       params::kPadTone,       0.0f);
    pPadLevel.bind(apvts,      params::kPadLevel,      80.0f);
    pPadRouting.bind(apvts,    params::kPadRouting,    0.0f);
    pPadHold.bind(apvts,       params::kPadHold,       0.0f);
    pPadOverdub.bind(apvts,    params::kPadOverdub,    0.0f);
    pPadReverse.bind(apvts,    params::kPadReverse,    0.0f);
    pExitMode.bind(apvts,      params::kExitMode,      0.0f);
    pExitTrigger.bind(apvts,   params::kExitTrigger,   0.0f);
    pExitTime.bind(apvts,      params::kExitTime,      50.0f);
    pExitAutoReset.bind(apvts, params::kExitAutoReset, 1.0f);
}

void Processor::reset()
{
    std::fill(macroDelayL.begin(), macroDelayL.end(), 0.0f);
    std::fill(macroDelayR.begin(), macroDelayR.end(), 0.0f);
    std::fill(exitBufL.begin(), exitBufL.end(), 0.0f);
    std::fill(exitBufR.begin(), exitBufR.end(), 0.0f);
    std::fill(exitEchoL.begin(), exitEchoL.end(), 0.0f);
    std::fill(exitEchoR.begin(), exitEchoR.end(), 0.0f);
    std::fill(inRollL.begin(), inRollL.end(), 0.0f);
    std::fill(inRollR.begin(), inRollR.end(), 0.0f);

    macroDelayWriteIdx = 0;
    exitWriteIdx = 0;
    exitEchoWriteIdx = 0;
    inRollWriteIdx = 0;
    inRollActive = false;

    for (auto& b : bandBuffers)
        b.reset();

    crossoverL.reset();
    crossoverR.reset();
    monoSubSideHpf1.reset();
    monoSubSideHpf2.reset();
    padToneFiltL.reset();
    padToneFiltR.reset();

    macroPitchShifter.reset();
    macroReverb.reset();
    macroFilterL.reset();
    macroFilterR.reset();
    macroNoiseFiltL.reset();
    macroNoiseFiltR.reset();

    for (size_t i = 0; i < padVoices.size(); ++i)
    {
        padVoices[i].active = false;
        padVoices[i].bank = nullptr;
        voiceBankIds[i].store(0, std::memory_order_release);
    }

    rampRunning = false;
    rampWasTriggered = false;
    rampElapsedBeats = 0.0;
    autoDropResetActive = false;
    effectiveFreeze = false;
    lastParamFreeze = false;
    dspMorphActive = false;
    dspSnapshotOverrideActive = false;
    duckEnv = 0.0f;

    exitWasActive = false;
    exitProgress = 0.0;
    exitCrossfade = 0.0f;
    crushHoldL = 0.0f;
    crushHoldR = 0.0f;
    crushPhase = 0.0;
    midiPadHeld = false;
    midiChromaticHeld = false;
    midiExitHeld = false;
    midiRampTriggerPulse = false;
    lastOverdubStep = -1;
}

void Processor::pruneRetiredBanksLocked()
{
    const uint64_t curEpoch = audioProcessEpoch.load(std::memory_order_acquire);
    retiredBanks.erase(
        std::remove_if(retiredBanks.begin(), retiredBanks.end(),
                       [&](const RetiredBankEntry& e)
                       {
                           if (!e.bank)
                               return true;
                           if (curEpoch < e.retiredAtEpoch + 2)
                               return false;
                           const uint64_t bid = e.bank->id;
                           for (const auto& vid : voiceBankIds)
                               if (vid.load(std::memory_order_acquire) == bid)
                                   return false;
                           return true;
                       }),
        retiredBanks.end());
}

void Processor::synthesizeFactoryDrums(double sampleRate)
{
    uint32_t seed = 0x51a9e773u;
    auto randFloat = [&]() -> float
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<int32_t>(seed)) * (1.0f / 2147483648.0f);
    };

    std::array<std::shared_ptr<StereoSampleBank>, 4> built;

    // 0: KICK
    {
        const int len = static_cast<int>(sampleRate * 0.38);
        auto bank = std::make_shared<StereoSampleBank>();
        bank->name = "SYNTH KICK";
        bank->isCustom = false;
        bank->left.resize(static_cast<size_t>(len));
        bank->right.resize(static_cast<size_t>(len));

        double phase = 0.0;
        for (int i = 0; i < len; ++i)
        {
            const double t = static_cast<double>(i) / sampleRate;
            const double freq = 48.0 + 135.0 * std::exp(-t / 0.022) + 220.0 * std::exp(-t / 0.003);
            phase += nbundle::dsp::kTwoPi * freq / sampleRate;
            const double ampEnv = std::exp(-t / 0.135) * (1.0 - std::exp(-t / 0.0008));
            const double click = std::exp(-t / 0.0022) * randFloat() * 0.35;
            const float s = static_cast<float>(std::tanh((std::sin(phase) * 1.35 + click) * ampEnv) * 0.92);
            bank->left[static_cast<size_t>(i)] = s;
            bank->right[static_cast<size_t>(i)] = s;
        }
        built[0] = std::move(bank);
    }

    // 1: SNARE
    {
        const int len = static_cast<int>(sampleRate * 0.24);
        auto bank = std::make_shared<StereoSampleBank>();
        bank->name = "SYNTH SNARE";
        bank->isCustom = false;
        bank->left.resize(static_cast<size_t>(len));
        bank->right.resize(static_cast<size_t>(len));

        nbundle::dsp::Biquad64 bpL, bpR;
        bpL.setBandpass(sampleRate, 2400.0, 0.85);
        bpR.setBandpass(sampleRate, 2550.0, 0.85);

        double phase = 0.0;
        for (int i = 0; i < len; ++i)
        {
            const double t = static_cast<double>(i) / sampleRate;
            const double freq = 148.0 + 85.0 * std::exp(-t / 0.015);
            phase += nbundle::dsp::kTwoPi * freq / sampleRate;
            const double body = std::sin(phase) * std::exp(-t / 0.055) * 0.72;
            const double wireEnv = std::exp(-t / 0.075);
            const double nL = bpL.process(randFloat()) * wireEnv * 1.15;
            const double nR = bpR.process(randFloat()) * wireEnv * 1.15;
            const double snap = std::exp(-t / 0.002) * 0.35;
            bank->left[static_cast<size_t>(i)]  = static_cast<float>(std::tanh(body + nL + snap) * 0.85);
            bank->right[static_cast<size_t>(i)] = static_cast<float>(std::tanh(body + nR + snap) * 0.85);
        }
        built[1] = std::move(bank);
    }

    // 2: CLAP
    {
        const int len = static_cast<int>(sampleRate * 0.22);
        auto bank = std::make_shared<StereoSampleBank>();
        bank->name = "SYNTH CLAP";
        bank->isCustom = false;
        bank->left.resize(static_cast<size_t>(len));
        bank->right.resize(static_cast<size_t>(len));

        nbundle::dsp::Biquad64 bpL, bpR;
        bpL.setBandpass(sampleRate, 1450.0, 1.3);
        bpR.setBandpass(sampleRate, 1520.0, 1.3);

        for (int i = 0; i < len; ++i)
        {
            const double t = static_cast<double>(i) / sampleRate;
            double burst = 0.0;
            constexpr std::array<double, 4> offsets { 0.0, 0.011, 0.022, 0.032 };
            for (int b = 0; b < 4; ++b)
            {
                const double dt = t - offsets[static_cast<size_t>(b)];
                if (dt >= 0.0)
                {
                    const double decay = (b == 3) ? 0.068 : 0.009;
                    burst += std::exp(-dt / decay) * ((b == 3) ? 0.95 : 0.75);
                }
            }
            const double nL = bpL.process(randFloat()) * burst * 1.45;
            const double nR = bpR.process(randFloat()) * burst * 1.45;
            bank->left[static_cast<size_t>(i)]  = static_cast<float>(std::tanh(nL) * 0.82);
            bank->right[static_cast<size_t>(i)] = static_cast<float>(std::tanh(nR) * 0.82);
        }
        built[2] = std::move(bank);
    }

    // 3: HI-HAT
    {
        const int len = static_cast<int>(sampleRate * 0.11);
        auto bank = std::make_shared<StereoSampleBank>();
        bank->name = "SYNTH HAT";
        bank->isCustom = false;
        bank->left.resize(static_cast<size_t>(len));
        bank->right.resize(static_cast<size_t>(len));

        nbundle::dsp::Biquad64 hpL, hpR;
        hpL.setHighpass(sampleRate, 6800.0, 0.9);
        hpR.setHighpass(sampleRate, 7100.0, 0.9);

        constexpr std::array<double, 6> freqs { 315.0, 442.0, 567.0, 725.0, 891.0, 1105.0 };
        std::array<double, 6> ph {};
        for (int i = 0; i < len; ++i)
        {
            const double t = static_cast<double>(i) / sampleRate;
            double metal = 0.0;
            for (size_t k = 0; k < 6; ++k)
            {
                ph[k] += nbundle::dsp::kTwoPi * freqs[k] / sampleRate;
                metal += (std::sin(ph[k]) >= 0.0 ? 0.16 : -0.16);
            }
            const double env = std::exp(-t / 0.028);
            const double sL = hpL.process(metal * 0.55 + randFloat() * 0.65) * env;
            const double sR = hpR.process(metal * 0.55 + randFloat() * 0.65) * env;
            bank->left[static_cast<size_t>(i)]  = static_cast<float>(std::tanh(sL * 1.5) * 0.72);
            bank->right[static_cast<size_t>(i)] = static_cast<float>(std::tanh(sR * 1.5) * 0.72);
        }
        built[3] = std::move(bank);
    }

    // Lock-free atomic publish (message/prepare thread only)
    std::lock_guard<std::mutex> lock(bankEditMutex);
    const uint64_t ep = audioProcessEpoch.load(std::memory_order_acquire);
    for (size_t i = 0; i < 4; ++i)
    {
        built[i]->id = nextBankId++;
        if (ownedFactoryBanks[i])
            retiredBanks.push_back({ ownedFactoryBanks[i], ep });
        ownedFactoryBanks[i] = built[i];
        activeFactorySlot[i].store(ownedFactoryBanks[i].get(), std::memory_order_release);
    }
    pruneRetiredBanksLocked();
}

bool Processor::loadCustomSample(int slotIndex, const juce::AudioBuffer<float>& sampleData, double fileSampleRate, const juce::String& name)
{
    if (slotIndex < 0 || slotIndex >= 4 || sampleData.getNumSamples() <= 0)
        return false;

    const double srcSr = std::max(8000.0, fileSampleRate);
    const double dstSr = std::max(8000.0, sr);
    const double ratio = srcSr / dstSr;
    const int srcLen = sampleData.getNumSamples();
    const int maxOutLen = static_cast<int>(dstSr * 4.0);
    const int dstLen = std::clamp(static_cast<int>(std::round(static_cast<double>(srcLen) / ratio)), 1, maxOutLen);

    auto bank = std::make_shared<StereoSampleBank>();
    bank->name = name;
    bank->isCustom = true;
    bank->left.resize(static_cast<size_t>(dstLen));
    bank->right.resize(static_cast<size_t>(dstLen));

    const float* srcL = sampleData.getReadPointer(0);
    const float* srcR = sampleData.getNumChannels() > 1 ? sampleData.getReadPointer(1) : srcL;

    float peak = 0.0001f;
    for (int i = 0; i < dstLen; ++i)
    {
        const double sp = static_cast<double>(i) * ratio;
        const int i0 = std::clamp(static_cast<int>(sp), 0, srcLen - 1);
        const int im1 = std::max(0, i0 - 1);
        const int i1 = std::min(i0 + 1, srcLen - 1);
        const int i2 = std::min(i0 + 2, srcLen - 1);
        const float frac = static_cast<float>(sp - std::floor(sp));
        const float l = evalHermite4(srcL[im1], srcL[i0], srcL[i1], srcL[i2], frac);
        const float r = evalHermite4(srcR[im1], srcR[i0], srcR[i1], srcR[i2], frac);
        bank->left[static_cast<size_t>(i)] = l;
        bank->right[static_cast<size_t>(i)] = r;
        peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
    }

    if (peak > 1.0f)
    {
        const float norm = 0.95f / peak;
        for (int i = 0; i < dstLen; ++i)
        {
            bank->left[static_cast<size_t>(i)] *= norm;
            bank->right[static_cast<size_t>(i)] *= norm;
        }
    }

    // Atomic pointer swap + deferred retirement (never blocks or frees on the audio thread)
    std::lock_guard<std::mutex> lock(bankEditMutex);
    const size_t s = static_cast<size_t>(slotIndex);
    bank->id = nextBankId++;
    const uint64_t ep = audioProcessEpoch.load(std::memory_order_acquire);
    if (ownedCustomBanks[s])
        retiredBanks.push_back({ ownedCustomBanks[s], ep });
    ownedCustomBanks[s] = bank;
    activeCustomSlot[s].store(ownedCustomBanks[s].get(), std::memory_order_release);
    pruneRetiredBanksLocked();
    return true;
}

void Processor::clearCustomSample(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= 4)
        return;
    std::lock_guard<std::mutex> lock(bankEditMutex);
    const size_t s = static_cast<size_t>(slotIndex);
    const uint64_t ep = audioProcessEpoch.load(std::memory_order_acquire);
    activeCustomSlot[s].store(nullptr, std::memory_order_release);
    if (ownedCustomBanks[s])
    {
        retiredBanks.push_back({ ownedCustomBanks[s], ep });
        ownedCustomBanks[s].reset();
    }
    pruneRetiredBanksLocked();
}

juce::String Processor::getSlotSampleName(int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= 4)
        return "INPUT ROLL";
    std::lock_guard<std::mutex> lock(bankEditMutex);
    const size_t s = static_cast<size_t>(slotIndex);
    if (ownedCustomBanks[s] && ownedCustomBanks[s]->isCustom)
        return ownedCustomBanks[s]->name;
    if (ownedFactoryBanks[s])
        return ownedFactoryBanks[s]->name;
    return "SYNTH";
}

bool Processor::hasCustomSample(int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= 4)
        return false;
    std::lock_guard<std::mutex> lock(bankEditMutex);
    const size_t s = static_cast<size_t>(slotIndex);
    return ownedCustomBanks[s] && ownedCustomBanks[s]->isCustom;
}

void Processor::clearOverdub()
{
    clearOverdubFlag.store(true, std::memory_order_release);
}

std::array<Processor::OverdubStepData, Processor::kOverdubSteps> Processor::getOverdubPatternSnapshot() const
{
    std::array<OverdubStepData, kOverdubSteps> out {};
    for (int s = 0; s < kOverdubSteps; ++s)
        out[static_cast<size_t>(s)] = unpackOverdubStep(overdubPackedAtomic[static_cast<size_t>(s)].load(std::memory_order_acquire));
    return out;
}

void Processor::loadOverdubPattern(const std::array<OverdubStepData, kOverdubSteps>& pattern)
{
    std::lock_guard<std::mutex> lock(overdubStateMutex);
    pendingOverdubLoad = pattern;
    for (int s = 0; s < kOverdubSteps; ++s)
    {
        const auto& st = pattern[static_cast<size_t>(s)];
        overdubPackedAtomic[static_cast<size_t>(s)].store(packOverdubStep(st), std::memory_order_release);
        overdubMaskAtomic[static_cast<size_t>(s)].store(st.active ? 1 : 0, std::memory_order_relaxed);
    }
    hasPendingOverdubLoad.store(true, std::memory_order_release);
}

void Processor::publishSnapshots(const std::array<DspSnapshot, 4>& snaps)
{
    const int cur = activeSnapshotBank.load(std::memory_order_acquire);
    const int next = 1 - cur;
    dspSnapshots[static_cast<size_t>(next)] = snaps;
    activeSnapshotBank.store(next, std::memory_order_release);
}

void Processor::panicClear()
{
    panicClearFlag.store(true, std::memory_order_release);
}

void Processor::triggerPadVoice(int slot, float pitchSt, bool reverse, float gain, float decayNorm)
{
    if (slot < 0 || slot >= 4)
        return;

    const size_t s = static_cast<size_t>(slot);
    const StereoSampleBank* bank = activeCustomSlot[s].load(std::memory_order_acquire);
    if (bank == nullptr)
        bank = activeFactorySlot[s].load(std::memory_order_acquire);
    if (bank == nullptr || bank->left.empty())
        return;

    int chosenIdx = 0;
    for (int idx = 0; idx < kMaxPadVoices; ++idx)
    {
        if (!padVoices[static_cast<size_t>(idx)].active)
        {
            chosenIdx = idx;
            break;
        }
    }

    auto& chosen = padVoices[static_cast<size_t>(chosenIdx)];
    chosen.active = true;
    chosen.slot = slot;
    chosen.bank = bank;
    voiceBankIds[static_cast<size_t>(chosenIdx)].store(bank->id, std::memory_order_release);
    chosen.reverse = reverse;
    chosen.step = std::pow(2.0, static_cast<double>(pitchSt) / 12.0);
    chosen.readPos = reverse ? static_cast<double>(bank->left.size() - 1) : 0.0;
    chosen.gain = gain;
    chosen.ageSamples = 0;
    chosen.envGain = 1.0f;

    // Decay shaper: 1.0 = full natural sample, 0.1 = ultra-tight 25 ms decay for 1/32 rolls
    if (decayNorm >= 0.99f)
    {
        chosen.decayCoeff = 1.0f;
    }
    else
    {
        const double decaySec = 0.025 + 0.45 * static_cast<double>(decayNorm * decayNorm);
        chosen.decayCoeff = static_cast<float>(std::exp(-1.0 / (decaySec * sr)));
    }
}

float Processor::nextNoiseSample() noexcept
{
    rngState = rngState * 1664525u + 1013904223u;
    return static_cast<float>(static_cast<int32_t>(rngState)) * (1.0f / 2147483648.0f);
}

void Processor::process(juce::AudioBuffer<float>& buffer,
                        juce::MidiBuffer& midi,
                        juce::AudioProcessorValueTreeState& apvts,
                        double hostBpm,
                        bool hostPlaying,
                        double hostPpq,
                        const juce::AudioBuffer<float>* sidechainBuffer)
{
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    if (boundState != &apvts)
        bindParameters(apvts);

    if (panicClearFlag.exchange(false, std::memory_order_acq_rel))
        reset();

    if (hasPendingOverdubLoad.exchange(false, std::memory_order_acq_rel))
    {
        int cnt = 0;
        for (int s = 0; s < kOverdubSteps; ++s)
        {
            overdubPattern[static_cast<size_t>(s)] = unpackOverdubStep(overdubPackedAtomic[static_cast<size_t>(s)].load(std::memory_order_acquire));
            if (overdubPattern[static_cast<size_t>(s)].active)
                ++cnt;
        }
        meterOverdubCount.store(cnt, std::memory_order_relaxed);
    }

    if (clearOverdubFlag.exchange(false, std::memory_order_acq_rel))
    {
        for (int s = 0; s < kOverdubSteps; ++s)
        {
            overdubPattern[static_cast<size_t>(s)] = OverdubStepData {};
            overdubPackedAtomic[static_cast<size_t>(s)].store(0u, std::memory_order_release);
            overdubMaskAtomic[static_cast<size_t>(s)].store(0, std::memory_order_relaxed);
        }
        meterOverdubCount.store(0, std::memory_order_relaxed);
    }

    // Load cached atomic parameters (zero APVTS string lookup on audio thread)
    const bool power       = pPower.loadBool();
    const bool quantize    = pQuantize.loadBool();
    const bool bpmSync     = pBpmSync.loadBool();
    const double manualBpm = static_cast<double>(pManualBpm.load());
    const double bpm       = std::clamp(bpmSync ? hostBpm : manualBpm, 40.0, 240.0);
    meterEffectiveBpm.store(bpm, std::memory_order_relaxed);

    const float inGainLin   = static_cast<float>(nbundle::dsp::dbToLin(pInputGain.load()));
    const float outGainLin  = static_cast<float>(nbundle::dsp::dbToLin(pOutputGain.load()));
    const float mixTarget   = pMix.load() * 0.01f;
    const bool monoSubOn    = pMonoSub.loadBool();
    float buildWidthT       = pBuildWidth.load() * 0.01f;
    float fxDuckT           = pFxDuck.load() * 0.01f;
    const int fxDuckMode    = std::clamp(pFxDuckMode.loadInt(), 0, params::kDuckModeCount - 1);

    const bool macroOn     = pMacroOn.loadBool();
    int macroMode          = std::clamp(pMacroMode.loadInt(), 0, params::kMacroModeCount - 1);
    const float paramMacroRaw = pMacroAmount.load();
    float macroAmtB        = macroOn ? (paramMacroRaw * 0.01f) : 0.0f;
    float macroSub1T       = pMacroSub1.load() * 0.01f;
    float macroSub2T       = pMacroSub2.load() * 0.01f;
    const bool paramFreeze = pMacroFreeze.loadBool();

    const bool rampTrigParam = pRampTrigger.loadBool();
    const int rampBarsIdx    = std::clamp(pRampBars.loadInt(), 0, params::kRampBarsCount - 1);
    const double rampTotalBeats = params::kRampBarsBeats[static_cast<size_t>(rampBarsIdx)];
    const int rampCurveIdx   = std::clamp(pRampCurve.loadInt(), 0, params::kRampCurveCount - 1);
    const bool rampAutoDrop  = pRampAutoDrop.loadBool();
    const bool rampPadRoll   = pRampPadRoll.loadBool();

    const bool bandOn      = pBandOn.loadBool();
    int bandMode           = std::clamp(pBandMode.loadInt(), 0, params::kBandModeCount - 1);
    float bandLowB         = bandOn ? (pBandLow.load() * 0.01f) : 0.0f;
    float bandMidT         = bandOn ? (pBandMid.load() * 0.01f) : 0.0f;
    float bandHighT        = bandOn ? (pBandHigh.load() * 0.01f) : 0.0f;
    float bandSubT         = pBandSub.load() * 0.01f;

    const int padSlotParam = std::clamp(pPadSlot.loadInt(), 0, params::kPadSlotCount - 1);
    const bool paramPadAct  = pPadActive.loadBool();
    const bool paramPadHold = pPadHold.loadBool();
    const float padPosPctB  = pPadPos.load();
    float padPitchParam     = pPadPitch.load();
    float padDecayN         = std::clamp(pPadDecay.load() * 0.01f, 0.1f, 1.0f);
    float padToneB          = pPadTone.load() * 0.01f;
    const float padLevelT   = pPadLevel.load() * 0.01f;
    const int padRouting    = std::clamp(pPadRouting.loadInt(), 0, params::kPadRoutingCount - 1);
    const bool padOverdub   = pPadOverdub.loadBool();
    const bool padReverse   = pPadReverse.loadBool();

    const int exitMode      = std::clamp(pExitMode.loadInt(), 0, params::kExitModeCount - 1);
    const bool paramExitAct = pExitTrigger.loadBool();
    const float exitTimeN   = pExitTime.load() * 0.01f;
    const bool exitAutoRst  = pExitAutoReset.loadBool();

    // Sync headless Freeze latch when APVTS parameter changes externally
    if (paramFreeze != lastParamFreeze)
    {
        effectiveFreeze = paramFreeze;
        lastParamFreeze = paramFreeze;
    }

    // Release headless Auto-Drop reset latch if host/user moves Macro or retriggers Pad
    if (autoDropResetActive)
    {
        if (std::abs(paramMacroRaw - lastParamMacroAmt) > 0.25f
            || (paramPadHold && !lastParamPadHold)
            || (paramPadAct && !lastParamPadActive)
            || (rampTrigParam && !rampWasTriggered))
        {
            autoDropResetActive = false;
        }
    }
    lastParamMacroAmt = paramMacroRaw;
    lastParamPadHold = paramPadHold;
    lastParamPadActive = paramPadAct;

    // MIDI Map (all performance state handled directly in DSP so plugin works identically headless!):
    // 36..40 (C1..E1): Pad Slots (Kick, Snare, Clap, Hat, In Roll)
    // 41 (F1): Exit Lever
    // 42 (F#1): Auto-Build Ramp Trigger
    // 43 (G1): Macro Freeze Toggle
    // 44..47 (G#1..B1): Snapshots S1..S4
    // 48..72 (C2..C4, C3=60): Chromatic Pad Roll Pitch
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            const int note = msg.getNoteNumber();
            if (note >= 36 && note <= 40)
            {
                midiPadHeld = true;
                midiPadSlot = note - 36;
                autoDropResetActive = false;
            }
            else if (note == 41)
            {
                midiExitHeld = true;
            }
            else if (note == 42)
            {
                midiRampTriggerPulse = true;
                autoDropResetActive = false;
            }
            else if (note == 43)
            {
                effectiveFreeze = !effectiveFreeze;
                pendingMidiFreezeToggle.store(true, std::memory_order_release);
                syncFreezeState.store(effectiveFreeze ? 1 : 0, std::memory_order_release);
            }
            else if (note >= 44 && note <= 47)
            {
                const int snapIdx = note - 44;
                pendingMidiSnapshot.store(snapIdx, std::memory_order_release);
                syncMidiSnapshot.store(snapIdx, std::memory_order_release);

                const auto& snaps = dspSnapshots[static_cast<size_t>(activeSnapshotBank.load(std::memory_order_acquire))];
                if (snaps[static_cast<size_t>(snapIdx)].valid)
                {
                    dspMorphFrom.valid       = true;
                    dspMorphFrom.macroMode   = macroMode;
                    dspMorphFrom.macroAmount = macroAmtB * 100.0f;
                    dspMorphFrom.macroSub1   = macroSub1T * 100.0f;
                    dspMorphFrom.macroSub2   = macroSub2T * 100.0f;
                    dspMorphFrom.macroFreeze = effectiveFreeze;
                    dspMorphFrom.bandMode    = bandMode;
                    dspMorphFrom.bandLow     = bandLowB * 100.0f;
                    dspMorphFrom.bandMid     = bandMidT * 100.0f;
                    dspMorphFrom.bandHigh    = bandHighT * 100.0f;
                    dspMorphFrom.bandSub     = bandSubT * 100.0f;
                    dspMorphFrom.fxDuck      = fxDuckT * 100.0f;
                    dspMorphFrom.buildWidth  = buildWidthT * 100.0f;
                    dspMorphFrom.padPitch    = padPitchParam;
                    dspMorphFrom.padDecay    = padDecayN * 100.0f;
                    dspMorphFrom.padTone     = padToneB * 100.0f;

                    dspMorphTo = snaps[static_cast<size_t>(snapIdx)];
                    dspMorphElapsedSec = 0.0;
                    dspMorphActive = true;
                    dspSnapshotOverrideActive = true;
                }
            }
            else if (note >= 48 && note <= 72)
            {
                midiChromaticHeld = true;
                midiChromaticOffsetSt = static_cast<float>(note - 60);
                autoDropResetActive = false;
            }
        }
        else if (msg.isNoteOff())
        {
            const int note = msg.getNoteNumber();
            if (note >= 36 && note <= 40 && (note - 36) == midiPadSlot)
                midiPadHeld = false;
            else if (note == 41)
                midiExitHeld = false;
            else if (note >= 48 && note <= 72 && static_cast<int>(midiChromaticOffsetSt + 60.0f) == note)
                midiChromaticHeld = false;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            midiPadHeld = false;
            midiChromaticHeld = false;
            midiExitHeld = false;
        }
    }

    // Advance sampleRate-accurate 200 ms DSP snapshot morph (works identically headless / editor closed)
    if (dspMorphActive)
    {
        constexpr double kMorphDurSec = 0.200;
        dspMorphElapsedSec += static_cast<double>(numSamples) / sr;
        const float rawT = static_cast<float>(std::clamp(dspMorphElapsedSec / kMorphDurSec, 0.0, 1.0));
        const float u = rawT * rawT * (3.0f - 2.0f * rawT);
        auto lerp = [u](float a, float b) { return a + (b - a) * u; };

        dspOverride = (u >= 0.5f) ? dspMorphTo : dspMorphFrom;
        dspOverride.macroAmount = lerp(dspMorphFrom.macroAmount, dspMorphTo.macroAmount);
        dspOverride.macroSub1   = lerp(dspMorphFrom.macroSub1,   dspMorphTo.macroSub1);
        dspOverride.macroSub2   = lerp(dspMorphFrom.macroSub2,   dspMorphTo.macroSub2);
        dspOverride.bandLow     = lerp(dspMorphFrom.bandLow,     dspMorphTo.bandLow);
        dspOverride.bandMid     = lerp(dspMorphFrom.bandMid,     dspMorphTo.bandMid);
        dspOverride.bandHigh    = lerp(dspMorphFrom.bandHigh,    dspMorphTo.bandHigh);
        dspOverride.bandSub     = lerp(dspMorphFrom.bandSub,     dspMorphTo.bandSub);
        dspOverride.fxDuck      = lerp(dspMorphFrom.fxDuck,      dspMorphTo.fxDuck);
        dspOverride.buildWidth  = lerp(dspMorphFrom.buildWidth,  dspMorphTo.buildWidth);
        dspOverride.padPitch    = lerp(dspMorphFrom.padPitch,    dspMorphTo.padPitch);
        dspOverride.padDecay    = lerp(dspMorphFrom.padDecay,    dspMorphTo.padDecay);
        dspOverride.padTone     = lerp(dspMorphFrom.padTone,     dspMorphTo.padTone);

        if (rawT >= 1.0f)
        {
            dspMorphActive = false;
            effectiveFreeze = dspMorphTo.macroFreeze;
        }
    }

    if (dspSnapshotOverrideActive)
    {
        macroMode   = std::clamp(dspOverride.macroMode, 0, params::kMacroModeCount - 1);
        macroAmtB   = macroOn ? (dspOverride.macroAmount * 0.01f) : 0.0f;
        macroSub1T  = dspOverride.macroSub1 * 0.01f;
        macroSub2T  = dspOverride.macroSub2 * 0.01f;
        effectiveFreeze = dspOverride.macroFreeze;
        bandMode    = std::clamp(dspOverride.bandMode, 0, params::kBandModeCount - 1);
        bandLowB    = bandOn ? (dspOverride.bandLow * 0.01f) : 0.0f;
        bandMidT    = bandOn ? (dspOverride.bandMid * 0.01f) : 0.0f;
        bandHighT   = bandOn ? (dspOverride.bandHigh * 0.01f) : 0.0f;
        bandSubT    = dspOverride.bandSub * 0.01f;
        fxDuckT     = dspOverride.fxDuck * 0.01f;
        buildWidthT = dspOverride.buildWidth * 0.01f;
        padPitchParam = dspOverride.padPitch;
        padDecayN   = std::clamp(dspOverride.padDecay * 0.01f, 0.1f, 1.0f);
        padToneB    = dspOverride.padTone * 0.01f;

        if (!dspMorphActive)
        {
            // Release override once host/APVTS catches up
            if (std::abs(paramMacroRaw - dspMorphTo.macroAmount) < 0.5f)
                dspSnapshotOverrideActive = false;
        }
    }

    if (autoDropResetActive)
        macroAmtB = 0.0f;

    const bool macroFreeze = effectiveFreeze;
    const int padSlot      = midiPadHeld ? midiPadSlot : padSlotParam;
    const bool padUserAct  = ((!autoDropResetActive) && (paramPadAct || paramPadHold))
                          || midiPadHeld || midiChromaticHeld;
    const float padPitchB  = padPitchParam + (midiChromaticHeld ? midiChromaticOffsetSt : 0.0f);
    const bool exitUserAct = paramExitAct || midiExitHeld;

    meterFreezeActive.store(macroFreeze, std::memory_order_relaxed);

    // Handle Auto-Build Ramp start/stop
    if ((rampTrigParam && !rampWasTriggered) || midiRampTriggerPulse)
    {
        rampRunning = true;
        rampElapsedBeats = 0.0;
        midiRampTriggerPulse = false;
    }
    else if (!rampTrigParam && rampWasTriggered)
    {
        rampRunning = false;
        rampElapsedBeats = 0.0;
    }
    rampWasTriggered = rampTrigParam;

    const double beatsPerSample = bpm / (60.0 * sr);
    if (bpmSync && hostPlaying && hostPpq >= 0.0)
        internalBeatPhase = hostPpq;

    float* chL = buffer.getWritePointer(0);
    float* chR = numChannels > 1 ? buffer.getWritePointer(1) : chL;

    if (!power)
    {
        float pkInL = 0.0f, pkInR = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            pkInL = std::max(pkInL, std::abs(chL[i]));
            pkInR = std::max(pkInR, std::abs(chR[i]));
        }
        const float dbL = static_cast<float>(nbundle::dsp::linToDb(pkInL));
        const float dbR = static_cast<float>(nbundle::dsp::linToDb(pkInR));
        meterInDbL.store(dbL, std::memory_order_relaxed);
        meterInDbR.store(dbR, std::memory_order_relaxed);
        meterOutDbL.store(dbL, std::memory_order_relaxed);
        meterOutDbR.store(dbR, std::memory_order_relaxed);
        meterFxActivity.store(0.0f, std::memory_order_relaxed);
        meterDuckGrDb.store(0.0f, std::memory_order_relaxed);
        return;
    }

    const double samplesPerBeat = (60.0 / bpm) * sr;

    // Configure Pad Tone bipolar tilt filter (block-rate)
    if (padToneB < -0.02f)
    {
        const double fc = 18000.0 * std::pow(0.035, static_cast<double>(-padToneB));
        padToneFiltL.setLowpass(sr, fc, 0.75);
        padToneFiltR.setLowpass(sr, fc, 0.75);
    }
    else if (padToneB > 0.02f)
    {
        const double fc = 45.0 * std::pow(95.0, static_cast<double>(padToneB));
        padToneFiltL.setHighpass(sr, fc, 0.75);
        padToneFiltR.setHighpass(sr, fc, 0.75);
    }
    else
    {
        padToneFiltL.setUnity();
        padToneFiltR.setUnity();
    }

    // Helper to update smooth TptSvf64 macro filter coefficients at control sub-rate (every 8 samples)
    auto updateMacroFilters = [&](float m, float s2) noexcept
    {
        if (macroMode == params::MacroBpfEcho)
        {
            const double fc = 260.0 * std::pow(18.0, static_cast<double>(m));
            const double q = 0.9 + static_cast<double>(s2) * 4.5;
            macroFilterL.setBandpass(sr, fc, q);
            macroFilterR.setBandpass(sr, fc, q);
        }
        else if (macroMode == params::MacroHpfEcho)
        {
            const double fc = 28.0 * std::pow(180.0, static_cast<double>(m));
            const double q = 0.707 + static_cast<double>(s2) * 3.8;
            macroFilterL.setHighpass(sr, fc, q);
            macroFilterR.setHighpass(sr, fc, q);
        }
        else if (macroMode == params::MacroLpfEcho)
        {
            const double fc = 18500.0 * std::pow(0.008, static_cast<double>(m));
            const double q = 0.707 + static_cast<double>(s2) * 3.8;
            macroFilterL.setLowpass(sr, fc, q);
            macroFilterR.setLowpass(sr, fc, q);
        }
        else if (macroMode == params::MacroNoise)
        {
            const double fc = 220.0 * std::pow(45.0, static_cast<double>(m));
            const double q = 0.8 + static_cast<double>(s2) * 5.0;
            macroNoiseFiltL.setBandpass(sr, fc, q);
            macroNoiseFiltR.setBandpass(sr, fc * 1.03, q);
            const double dryHpf = 25.0 * std::pow(35.0, static_cast<double>(m * m));
            macroFilterL.setHighpass(sr, dryHpf, 0.707);
            macroFilterR.setHighpass(sr, dryHpf, 0.707);
        }
        else if (macroMode == params::MacroReverbUp)
        {
            const double fc = 120.0 * std::pow(18.0, static_cast<double>(m));
            macroFilterL.setHighpass(sr, fc, 0.75);
            macroFilterR.setHighpass(sr, fc, 0.75);
        }
        else if (macroMode == params::MacroReverbDown)
        {
            const double fc = 14000.0 * std::pow(0.05, static_cast<double>(m));
            macroFilterL.setLowpass(sr, fc, 0.75);
            macroFilterR.setLowpass(sr, fc, 0.75);
        }
        else
        {
            macroFilterL.setUnity();
            macroFilterR.setUnity();
        }
    };
    updateMacroFilters(static_cast<float>(smMacroAmt.value), static_cast<float>(smMacroSub2.value));

    const float* scL = (sidechainBuffer && sidechainBuffer->getNumChannels() > 0) ? sidechainBuffer->getReadPointer(0) : nullptr;
    const float* scR = (sidechainBuffer && sidechainBuffer->getNumChannels() > 1) ? sidechainBuffer->getReadPointer(1) : scL;

    float pkInL = 0.0f, pkInR = 0.0f;
    float pkOutL = 0.0f, pkOutR = 0.0f;
    float accBandLow = 0.0f, accBandMid = 0.0f, accBandHigh = 0.0f;
    float accFxDelta = 0.0f;
    float maxDuckGrDb = 0.0f;

    const float gateAttCoeff = static_cast<float>(std::exp(-1.0 / (0.002 * sr)));
    const float gateRelCoeff = static_cast<float>(std::exp(-1.0 / ((0.030 + 0.160 * static_cast<double>(bandSubT)) * sr)));
    const float smoothEdgeCoeff = static_cast<float>(std::exp(-1.0 / (0.002 * sr)));
    const float duckAttCoeff = static_cast<float>(std::exp(-1.0 / (0.004 * sr)));
    const float duckRelCoeff = static_cast<float>(std::exp(-1.0 / (0.140 * sr)));

    int latestPadDiv = params::padPosToDivIndex(padPosPctB);
    bool latestPadAct = padUserAct;
    bool latestExitAct = exitUserAct;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inG  = static_cast<float>(smInGain.next(inGainLin));
        const float outG = static_cast<float>(smOutGain.next(outGainLin));
        const float mix  = static_cast<float>(smMix.next(mixTarget));

        const float dryL = chL[i] * inG;
        const float dryR = chR[i] * inG;

        pkInL = std::max(pkInL, std::abs(dryL));
        pkInR = std::max(pkInR, std::abs(dryR));

        // Advance beat clock
        const double prevBeat = internalBeatPhase;
        internalBeatPhase += beatsPerSample;
        const double curBeat = internalBeatPhase;

        // =====================================================================
        // AUTO-BUILD RAMP & DROP AUTOMATOR
        // =====================================================================
        float rampShaped = 0.0f;
        bool rampExitOverride = false;
        bool rampPadOverride = false;
        float rampPadPosPct = padPosPctB;
        float rampPadPitchAdd = 0.0f;

        if (rampRunning)
        {
            rampElapsedBeats += beatsPerSample;
            const double rawProg = std::clamp(rampElapsedBeats / rampTotalBeats, 0.0, 1.0);

            if (rampCurveIdx == params::CurveLin)
                rampShaped = static_cast<float>(rawProg);
            else if (rampCurveIdx == params::CurveExp)
                rampShaped = static_cast<float>(std::pow(rawProg, 1.85));
            else
                rampShaped = static_cast<float>(rawProg * rawProg * (3.0 - 2.0 * rawProg));

            // Progressive snare/pad roll acceleration during second half of ramp
            if (rampPadRoll && rawProg >= 0.25 && (!rampAutoDrop || (rampTotalBeats - rampElapsedBeats) > 1.0))
            {
                rampPadOverride = true;
                if (rawProg < 0.50)      rampPadPosPct = 42.0f; // 1/4
                else if (rawProg < 0.72) rampPadPosPct = 58.0f; // 1/8
                else if (rawProg < 0.88) rampPadPosPct = 76.0f; // 1/16
                else                     rampPadPosPct = 92.0f; // 1/32
                rampPadPitchAdd = static_cast<float>((rawProg - 0.25) / 0.75) * 7.0f;
            }

            // Auto-Drop Exit FX on the final beat before Beat 1 of the drop
            if (rampAutoDrop && (rampTotalBeats - rampElapsedBeats) <= 1.0 && rawProg < 1.0)
                rampExitOverride = true;

            if (rampElapsedBeats >= rampTotalBeats)
            {
                rampRunning = false;
                rampElapsedBeats = 0.0;
                pendingRampComplete.store(true, std::memory_order_release);
                syncRampComplete.store(true, std::memory_order_release);
                if (rampAutoDrop)
                {
                    autoDropResetActive = true;
                    pendingAutoReset.store(true, std::memory_order_release);
                    syncAutoReset.store(true, std::memory_order_release);
                }
            }
        }

        const float effMacroTarget = rampRunning ? std::max(macroAmtB, rampShaped) : (autoDropResetActive ? 0.0f : macroAmtB);
        const float effBandLowT    = (rampRunning && bandMode == params::BandCutAdd)
                                        ? std::min(bandLowB, -0.75f * rampShaped)
                                        : bandLowB;

        const float mAmt   = static_cast<float>(smMacroAmt.next(effMacroTarget));
        const float mSub1  = static_cast<float>(smMacroSub1.next(macroSub1T));
        const float mSub2  = static_cast<float>(smMacroSub2.next(macroSub2T));
        if ((i & 7) == 0)
            updateMacroFilters(macroFreeze ? std::max(mAmt, 0.55f) : mAmt, mSub2);
        const float bLow   = static_cast<float>(smBandLow.next(effBandLowT));
        const float bMid   = static_cast<float>(smBandMid.next(bandMidT));
        const float bHigh  = static_cast<float>(smBandHigh.next(bandHighT));
        const float bSub   = static_cast<float>(smBandSub.next(bandSubT));
        const float pLvl   = static_cast<float>(smPadLevel.next(padLevelT));
        const float duckD  = static_cast<float>(smFxDuck.next(fxDuckT));
        const float widthD = static_cast<float>(smBuildWidth.next(buildWidthT));

        const bool padActive   = padUserAct || rampPadOverride;
        const float effPadPos  = rampPadOverride ? rampPadPosPct : padPosPctB;
        const int padDivIdx    = params::padPosToDivIndex(effPadPos);
        const double padDivBeats = params::kPadDivBeats[static_cast<size_t>(padDivIdx)];
        const float effPadPitch = std::clamp(padPitchB + rampPadPitchAdd, -12.0f, 18.0f);
        const bool exitActive  = exitUserAct || rampExitOverride;

        latestPadDiv = padDivIdx;
        latestPadAct = padActive;
        latestExitAct = exitActive;

        // Current 1/32 step inside 1-bar (4-beat) loop
        const double barBeat = std::fmod(std::max(0.0, curBeat), 4.0);
        const int curStep = std::clamp(static_cast<int>(barBeat * 8.0), 0, kOverdubSteps - 1);

        inRollL[static_cast<size_t>(inRollWriteIdx)] = dryL;
        inRollR[static_cast<size_t>(inRollWriteIdx)] = dryR;

        // =====================================================================
        // PAD ROLL GENERATOR (can be routed PRE FX or POST FX)
        // =====================================================================
        const double swingNorm = static_cast<double>(stutterSwingPct.load(std::memory_order_relaxed)) / 50.0;
        auto warpSwingBeat = [swingNorm](double beat, double divBeats) noexcept -> double
        {
            if (std::abs(swingNorm) <= 1.0e-4 || divBeats <= 1.0e-6)
                return beat / divBeats;
            const double u = beat / divBeats;
            const double pairIdx = std::floor(u * 0.5);
            const double pairFrac = u - pairIdx * 2.0;
            const double split = 1.0 + swingNorm * 0.33;
            return pairIdx * 2.0 + ((pairFrac < split) ? (pairFrac / split) : (1.0 + (pairFrac - split) / (2.0 - split)));
        };

        bool firePad = false;
        if (padActive && padSlot < 4)
        {
            if (quantize)
            {
                const int64_t prevSlot = static_cast<int64_t>(std::floor(warpSwingBeat(prevBeat, padDivBeats)));
                const int64_t curSlot  = static_cast<int64_t>(std::floor(warpSwingBeat(curBeat, padDivBeats)));
                if (curSlot != prevSlot || (curBeat - lastPadTriggerBeat) > padDivBeats * 1.05)
                {
                    firePad = true;
                    lastPadTriggerBeat = curBeat;
                }
            }
            else if ((curBeat - lastPadTriggerBeat) >= padDivBeats)
            {
                firePad = true;
                lastPadTriggerBeat = curBeat;
            }
        }
        else if (!padActive)
        {
            lastPadTriggerBeat = curBeat - 10.0;
        }

        if (curStep != lastOverdubStep)
        {
            lastOverdubStep = curStep;
            if (padOverdub)
            {
                if (padUserAct && padSlot < 4)
                {
                    auto& step = overdubPattern[static_cast<size_t>(curStep)];
                    step.active = true;
                    step.slot = padSlot;
                    step.pitchSt = effPadPitch;
                    step.reverse = padReverse;
                    overdubPackedAtomic[static_cast<size_t>(curStep)].store(packOverdubStep(step), std::memory_order_release);
                    overdubMaskAtomic[static_cast<size_t>(curStep)].store(1, std::memory_order_relaxed);

                    int cnt = 0;
                    for (int s = 0; s < kOverdubSteps; ++s)
                        if (overdubPattern[static_cast<size_t>(s)].active) ++cnt;
                    meterOverdubCount.store(cnt, std::memory_order_relaxed);
                }
                else
                {
                    const auto& step = overdubPattern[static_cast<size_t>(curStep)];
                    if (step.active)
                        triggerPadVoice(step.slot, step.pitchSt, step.reverse, pLvl, padDecayN);
                }
            }
        }

        if (firePad)
            triggerPadVoice(padSlot, effPadPitch, padReverse, pLvl, padDecayN);

        float padBusL = 0.0f, padBusR = 0.0f;
        for (size_t vi = 0; vi < padVoices.size(); ++vi)
        {
            auto& v = padVoices[vi];
            if (!v.active || v.bank == nullptr) continue;
            const auto& bank = *v.bank;
            const int len = static_cast<int>(bank.left.size());
            if (len <= 1 || v.readPos < 0.0 || v.readPos >= static_cast<double>(len))
            {
                v.active = false;
                v.bank = nullptr;
                voiceBankIds[vi].store(0, std::memory_order_release);
                continue;
            }

            // 4-point cubic Hermite sample interpolation
            const float sL = readSampleHermite(bank.left, v.readPos);
            const float sR = readSampleHermite(bank.right, v.readPos);

            padBusL += sL * v.gain * v.envGain;
            padBusR += sR * v.gain * v.envGain;

            v.envGain *= v.decayCoeff;
            v.readPos += v.reverse ? -v.step : v.step;
            if (v.readPos < 0.0 || v.readPos >= static_cast<double>(len - 1) || v.envGain < 0.0005f)
            {
                v.active = false;
                v.bank = nullptr;
                voiceBankIds[vi].store(0, std::memory_order_release);
            }
        }
        padBusL = static_cast<float>(padToneFiltL.process(padBusL));
        padBusR = static_cast<float>(padToneFiltR.process(padBusR));

        float sigL = dryL;
        float sigR = dryR;

        if (padRouting == params::PadPreFx)
        {
            sigL += padBusL;
            sigR += padBusR;
        }

        // Input Roll (Slot 4) with 4-pt Hermite interpolation + click-free loop-seam crossfade
        if (padActive && padSlot == params::SlotInRoll)
        {
            const double rollLenSamp = std::clamp(padDivBeats * samplesPerBeat, 64.0, static_cast<double>(maxDelaySamples - 64));
            if (!inRollActive)
            {
                inRollActive = true;
                inRollStart = static_cast<double>(inRollWriteIdx) - rollLenSamp;
                inRollPos = padReverse ? (rollLenSamp - 1.0) : 0.0;
            }
            const double pitchRatio = std::pow(2.0, static_cast<double>(effPadPitch) / 12.0);
            const double readIdx = inRollStart + inRollPos;
            float rL = readBufferHermite(inRollL, readIdx);
            float rR = readBufferHermite(inRollR, readIdx);

            // Click-free micro-crossfade across loop seam
            const double xfLen = std::min(64.0, rollLenSamp * 0.25);
            if (!padReverse && inRollPos >= rollLenSamp - xfLen)
            {
                const float alpha = static_cast<float>(std::clamp((inRollPos - (rollLenSamp - xfLen)) / std::max(1.0, xfLen), 0.0, 1.0));
                const double headIdx = inRollStart + (inRollPos - rollLenSamp);
                rL = rL * (1.0f - alpha) + readBufferHermite(inRollL, headIdx) * alpha;
                rR = rR * (1.0f - alpha) + readBufferHermite(inRollR, headIdx) * alpha;
            }
            else if (padReverse && inRollPos < xfLen)
            {
                const float alpha = static_cast<float>(std::clamp((xfLen - inRollPos) / std::max(1.0, xfLen), 0.0, 1.0));
                const double tailIdx = inRollStart + (rollLenSamp + inRollPos);
                rL = rL * (1.0f - alpha) + readBufferHermite(inRollL, tailIdx) * alpha;
                rR = rR * (1.0f - alpha) + readBufferHermite(inRollR, tailIdx) * alpha;
            }

            sigL = sigL * (1.0f - pLvl) + rL * pLvl;
            sigR = sigR * (1.0f - pLvl) + rR * pLvl;

            inRollPos += padReverse ? -pitchRatio : pitchRatio;
            if (inRollPos >= rollLenSamp) inRollPos -= rollLenSamp;
            if (inRollPos < 0.0) inRollPos += rollLenSamp;
        }
        else
        {
            inRollActive = false;
        }
        inRollWriteIdx = (inRollWriteIdx + 1) % maxDelaySamples;

        // =====================================================================
        // STAGE 2: BAND FX (Phase-Coherent 3-Band LR4 Isolator / Chop-Roll / Gate-Drive)
        // =====================================================================
        const bool anyBandActive = (std::abs(bLow) > 0.002f || std::abs(bMid) > 0.002f || std::abs(bHigh) > 0.002f);
        double dLowL = 0.0, dMidL = 0.0, dHighL = 0.0;
        double dLowR = 0.0, dMidR = 0.0, dHighR = 0.0;
        crossoverL.process(static_cast<double>(sigL), dLowL, dMidL, dHighL);
        crossoverR.process(static_cast<double>(sigR), dLowR, dMidR, dHighR);
        float lowL  = static_cast<float>(dLowL),  lowR  = static_cast<float>(dLowR);
        float midL  = static_cast<float>(dMidL),  midR  = static_cast<float>(dMidR);
        float highL = static_cast<float>(dHighL), highR = static_cast<float>(dHighR);

        accBandLow  = std::max(accBandLow,  std::max(std::abs(lowL),  std::abs(lowR)));
        accBandMid  = std::max(accBandMid,  std::max(std::abs(midL),  std::abs(midR)));
        accBandHigh = std::max(accBandHigh, std::max(std::abs(highL), std::abs(highR)));

        if (anyBandActive)
        {
            float* bandL[3] = { &lowL, &midL, &highL };
            float* bandR[3] = { &lowR, &midR, &highR };
            const float vals[3] = { bLow, bMid, bHigh };

            for (int b = 0; b < 3; ++b)
            {
                const float v = vals[b];
                auto& bb = bandBuffers[static_cast<size_t>(b)];
                float sL = *bandL[b];
                float sR = *bandR[b];

                bb.bufL[static_cast<size_t>(bb.writeIdx)] = sL;
                bb.bufR[static_cast<size_t>(bb.writeIdx)] = sR;

                if (bandMode == params::BandCutAdd)
                {
                    bb.rolling = false;
                    if (v < 0.0f)
                    {
                        const float g = std::pow(std::clamp(1.0f + v, 0.0f, 1.0f), 1.85f);
                        sL *= g;
                        sR *= g;
                    }
                    else if (v > 0.0f)
                    {
                        const float boost = 1.0f + v * (2.2f + 1.4f * bSub);
                        sL = std::tanh(sL * boost * 0.85f) / 0.85f;
                        sR = std::tanh(sR * boost * 0.85f) / 0.85f;
                    }
                }
                else if (bandMode == params::BandChopRoll)
                {
                    if (v < -0.02f)
                    {
                        bb.rolling = false;
                        const float depth = -v;
                        const int divIdx = std::clamp(1 + static_cast<int>(depth * 4.99f), 1, 5);
                        const double divBeats = params::kPadDivBeats[static_cast<size_t>(divIdx)];
                        const double frac = std::fmod(std::max(0.0, curBeat) / divBeats, 1.0);
                        const double duty = 0.22 + 0.56 * static_cast<double>(bSub);
                        const float targetGate = (frac < duty) ? 1.0f : (1.0f - depth);
                        bandChopSmooth[static_cast<size_t>(b)] = targetGate + smoothEdgeCoeff * (bandChopSmooth[static_cast<size_t>(b)] - targetGate);
                        sL *= bandChopSmooth[static_cast<size_t>(b)];
                        sR *= bandChopSmooth[static_cast<size_t>(b)];
                    }
                    else if (v > 0.02f)
                    {
                        const int divIdx = std::clamp(static_cast<int>(v * 5.99f), 0, 5);
                        const int desiredLen = std::clamp(static_cast<int>(params::kPadDivBeats[static_cast<size_t>(divIdx)] * samplesPerBeat), 64, maxDelaySamples - 64);
                        if (!bb.rolling)
                        {
                            bb.rolling = true;
                            bb.rollLen = desiredLen;
                            bb.rollStart = (bb.writeIdx - bb.rollLen + maxDelaySamples) % maxDelaySamples;
                            bb.rollPos = 0;
                        }
                        else
                        {
                            bb.rollLen = desiredLen;
                        }
                        const int rIdx = (bb.rollStart + (bb.rollPos % bb.rollLen)) % maxDelaySamples;
                        sL = bb.bufL[static_cast<size_t>(rIdx)];
                        sR = bb.bufR[static_cast<size_t>(rIdx)];
                        // Click-free micro-crossfade across band beat-roll loop seam
                        const int xfLen = std::min(64, std::max(4, bb.rollLen / 4));
                        const int posInLoop = bb.rollPos % bb.rollLen;
                        if (posInLoop >= bb.rollLen - xfLen)
                        {
                            const float alpha = static_cast<float>(posInLoop - (bb.rollLen - xfLen)) / static_cast<float>(xfLen);
                            const int headIdx = (bb.rollStart + (posInLoop - bb.rollLen) + maxDelaySamples) % maxDelaySamples;
                            sL = sL * (1.0f - alpha) + bb.bufL[static_cast<size_t>(headIdx)] * alpha;
                            sR = sR * (1.0f - alpha) + bb.bufR[static_cast<size_t>(headIdx)] * alpha;
                        }
                        bb.rollPos = (bb.rollPos + 1) % bb.rollLen;
                    }
                    else
                    {
                        bb.rolling = false;
                    }
                }
                else // BandGateDrive
                {
                    bb.rolling = false;
                    if (v < -0.02f)
                    {
                        const float peak = std::max(std::abs(sL), std::abs(sR));
                        if (peak > bb.env)
                            bb.env = peak + gateAttCoeff * (bb.env - peak);
                        else
                            bb.env = peak + gateRelCoeff * (bb.env - peak);

                        const float thresh = 0.01f + (-v) * 0.42f;
                        const float targetG = (bb.env >= thresh) ? 1.0f : std::clamp(bb.env / std::max(0.001f, thresh), 0.0f, 1.0f) * (1.0f + v);
                        bandGateSmooth[static_cast<size_t>(b)] = targetG + smoothEdgeCoeff * (bandGateSmooth[static_cast<size_t>(b)] - targetG);
                        sL *= bandGateSmooth[static_cast<size_t>(b)];
                        sR *= bandGateSmooth[static_cast<size_t>(b)];
                    }
                    else if (v > 0.02f)
                    {
                        const float drive = 1.0f + v * (10.0f + 6.0f * bSub);
                        const float comp = 1.0f / (1.0f + v * 0.55f);
                        sL = std::tanh(sL * drive) * comp;
                        sR = std::tanh(sR * drive) * comp;
                    }
                }

                bb.writeIdx = (bb.writeIdx + 1) % maxDelaySamples;
                *bandL[b] = sL;
                *bandR[b] = sR;
            }

            sigL = lowL + midL + highL;
            sigR = lowR + midR + highR;
        }
        else
        {
            for (int b = 0; b < 3; ++b)
            {
                auto& bb = bandBuffers[static_cast<size_t>(b)];
                bb.rolling = false;
                bb.writeIdx = (bb.writeIdx + 1) % maxDelaySamples;
            }
        }

        // =====================================================================
        // STAGE 3: MACRO FX (10 Modes + FREEZE + FX DUCK + AUTO BUILD WIDTH)
        // =====================================================================
        float postMacroL = sigL;
        float postMacroR = sigR;
        const float effMacroAmt = macroFreeze ? std::max(mAmt, 0.55f) : mAmt;

        if (effMacroAmt > 0.001f)
        {
            const int macroDivIdx = std::clamp(static_cast<int>(mSub1 * 5.99f), 0, 5);
            double targetDelaySamp = params::kPadDivBeats[static_cast<size_t>(macroDivIdx)] * samplesPerBeat;

            if (macroMode == params::MacroSpiralUp)
                targetDelaySamp *= (1.15 - 0.65 * static_cast<double>(effMacroAmt));
            else if (macroMode == params::MacroSpiralDown)
                targetDelaySamp *= (0.65 + 0.95 * static_cast<double>(effMacroAmt));

            targetDelaySamp = std::clamp(targetDelaySamp, 64.0, static_cast<double>(maxDelaySamples - 64));
            macroDelayReadSmooth += 0.0015 * (targetDelaySamp - macroDelayReadSmooth);

            const float delL = readDelayHermite(macroDelayL, macroDelayWriteIdx, macroDelayReadSmooth);
            const float delR = readDelayHermite(macroDelayR, macroDelayWriteIdx, macroDelayReadSmooth * (1.0 + 0.015 * static_cast<double>(mSub2)));

            const float delayInScale = macroFreeze ? 0.0f : 1.0f;

            switch (macroMode)
            {
                case params::MacroNoise:
                {
                    const int rateIdx = std::clamp(1 + static_cast<int>(mSub1 * 4.99f), 1, 5);
                    const double divBeats = params::kPadDivBeats[static_cast<size_t>(rateIdx)];
                    const double lfo = 0.55 + 0.45 * std::sin(nbundle::dsp::kTwoPi * (curBeat / divBeats));
                    const float nL = static_cast<float>(macroNoiseFiltL.process(nextNoiseSample())) * static_cast<float>(lfo) * 1.4f;
                    const float nR = static_cast<float>(macroNoiseFiltR.process(nextNoiseSample())) * static_cast<float>(lfo) * 1.4f;
                    const float hpfDryL = static_cast<float>(macroFilterL.process(sigL));
                    const float hpfDryR = static_cast<float>(macroFilterR.process(sigR));
                    postMacroL = sigL * (1.0f - effMacroAmt * 0.5f) + hpfDryL * (effMacroAmt * 0.5f) + nL * effMacroAmt * 0.75f;
                    postMacroR = sigR * (1.0f - effMacroAmt * 0.5f) + hpfDryR * (effMacroAmt * 0.5f) + nR * effMacroAmt * 0.75f;
                    macroDelayL[static_cast<size_t>(macroDelayWriteIdx)] = 0.0f;
                    macroDelayR[static_cast<size_t>(macroDelayWriteIdx)] = 0.0f;
                    break;
                }
                case params::MacroEcho:
                {
                    const float fb = macroFreeze ? 0.996f : (0.25f + 0.62f * effMacroAmt);
                    const float cross = 0.25f * mSub2;
                    macroDelayL[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(sigL * delayInScale + (delL * (1.0f - cross) + delR * cross) * fb);
                    macroDelayR[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(sigR * delayInScale + (delR * (1.0f - cross) + delL * cross) * fb);
                    postMacroL = sigL + delL * effMacroAmt * 0.9f;
                    postMacroR = sigR + delR * effMacroAmt * 0.9f;
                    break;
                }
                case params::MacroBpfEcho:
                {
                    const float fL = static_cast<float>(macroFilterL.process(sigL)) * 1.45f;
                    const float fR = static_cast<float>(macroFilterR.process(sigR)) * 1.45f;
                    const float fb = macroFreeze ? 0.996f : (0.30f + 0.56f * effMacroAmt);
                    macroDelayL[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(fL * delayInScale + delL * fb);
                    macroDelayR[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(fR * delayInScale + delR * fb);
                    postMacroL = sigL * (1.0f - effMacroAmt * 0.35f) + (fL + delL) * effMacroAmt * 0.75f;
                    postMacroR = sigR * (1.0f - effMacroAmt * 0.35f) + (fR + delR) * effMacroAmt * 0.75f;
                    break;
                }
                case params::MacroSpiralUp:
                {
                    const float pitchSt = 0.5f + (1.5f + 5.5f * mSub2) * effMacroAmt;
                    float psL = 0.0f, psR = 0.0f;
                    macroPitchShifter.process(delL, delR, pitchSt, psL, psR);
                    const float fb = macroFreeze ? 0.995f : (0.32f + 0.54f * effMacroAmt);
                    macroDelayL[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(sigL * 0.85f * delayInScale + psL * fb);
                    macroDelayR[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(sigR * 0.85f * delayInScale + psR * fb);
                    postMacroL = sigL * (1.0f - effMacroAmt * 0.30f) + psL * effMacroAmt * 0.95f;
                    postMacroR = sigR * (1.0f - effMacroAmt * 0.30f) + psR * effMacroAmt * 0.95f;
                    break;
                }
                case params::MacroReverbUp:
                {
                    const float fb = 0.52f + 0.36f * mSub1 * (0.4f + 0.6f * effMacroAmt);
                    const float damp = 0.12f + 0.25f * (1.0f - mSub2);
                    float rvL = 0.0f, rvR = 0.0f;
                    macroReverb.process(sigL, sigR, fb, damp, macroFreeze, rvL, rvR);
                    float psL = 0.0f, psR = 0.0f;
                    macroPitchShifter.process(rvL, rvR, (2.0f + 10.0f * mSub2) * effMacroAmt, psL, psR);
                    const float dryHpL = static_cast<float>(macroFilterL.process(sigL));
                    const float dryHpR = static_cast<float>(macroFilterR.process(sigR));
                    postMacroL = dryHpL * (1.0f - effMacroAmt * 0.55f) + (rvL * 0.5f + psL * 0.65f) * effMacroAmt;
                    postMacroR = dryHpR * (1.0f - effMacroAmt * 0.55f) + (rvR * 0.5f + psR * 0.65f) * effMacroAmt;
                    break;
                }
                case params::MacroHpfEcho:
                {
                    const float fL = static_cast<float>(macroFilterL.process(sigL));
                    const float fR = static_cast<float>(macroFilterR.process(sigR));
                    const float fb = macroFreeze ? 0.996f : (0.28f + 0.55f * effMacroAmt);
                    macroDelayL[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(fL * delayInScale + delL * fb);
                    macroDelayR[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(fR * delayInScale + delR * fb);
                    postMacroL = fL + delL * effMacroAmt * 0.72f;
                    postMacroR = fR + delR * effMacroAmt * 0.72f;
                    break;
                }
                case params::MacroLpfEcho:
                {
                    const float fL = static_cast<float>(macroFilterL.process(sigL));
                    const float fR = static_cast<float>(macroFilterR.process(sigR));
                    const float fb = macroFreeze ? 0.996f : (0.28f + 0.55f * effMacroAmt);
                    macroDelayL[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(fL * delayInScale + delL * fb);
                    macroDelayR[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(fR * delayInScale + delR * fb);
                    postMacroL = fL + delL * effMacroAmt * 0.72f;
                    postMacroR = fR + delR * effMacroAmt * 0.72f;
                    break;
                }
                case params::MacroCrushEcho:
                {
                    const double downsample = 1.0 + static_cast<double>(effMacroAmt * effMacroAmt) * (8.0 + 28.0 * static_cast<double>(mSub2));
                    crushPhase += 1.0;
                    if (crushPhase >= downsample)
                    {
                        crushPhase -= downsample;
                        const float bits = 14.0f - effMacroAmt * (8.0f + 3.0f * mSub2);
                        const float levels = std::pow(2.0f, std::clamp(bits, 2.5f, 16.0f));
                        crushHoldL = std::round(sigL * levels) / levels;
                        crushHoldR = std::round(sigR * levels) / levels;
                    }
                    const float fb = macroFreeze ? 0.996f : (0.25f + 0.52f * effMacroAmt);
                    macroDelayL[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(crushHoldL * delayInScale + delL * fb);
                    macroDelayR[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(crushHoldR * delayInScale + delR * fb);
                    postMacroL = sigL * (1.0f - effMacroAmt * 0.85f) + crushHoldL * (effMacroAmt * 0.85f) + delL * effMacroAmt * 0.60f;
                    postMacroR = sigR * (1.0f - effMacroAmt * 0.85f) + crushHoldR * (effMacroAmt * 0.85f) + delR * effMacroAmt * 0.60f;
                    break;
                }
                case params::MacroSpiralDown:
                {
                    const float pitchSt = -(0.5f + (1.5f + 5.5f * mSub2) * effMacroAmt);
                    float psL = 0.0f, psR = 0.0f;
                    macroPitchShifter.process(delL, delR, pitchSt, psL, psR);
                    const float fb = macroFreeze ? 0.995f : (0.32f + 0.54f * effMacroAmt);
                    macroDelayL[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(sigL * 0.85f * delayInScale + psL * fb);
                    macroDelayR[static_cast<size_t>(macroDelayWriteIdx)] = std::tanh(sigR * 0.85f * delayInScale + psR * fb);
                    postMacroL = sigL * (1.0f - effMacroAmt * 0.35f) + psL * effMacroAmt * 0.95f;
                    postMacroR = sigR * (1.0f - effMacroAmt * 0.35f) + psR * effMacroAmt * 0.95f;
                    break;
                }
                case params::MacroReverbDown:
                default:
                {
                    const float fb = 0.52f + 0.36f * mSub1 * (0.4f + 0.6f * effMacroAmt);
                    const float damp = 0.35f + 0.45f * mSub2;
                    float rvL = 0.0f, rvR = 0.0f;
                    macroReverb.process(sigL, sigR, fb, damp, macroFreeze, rvL, rvR);
                    float psL = 0.0f, psR = 0.0f;
                    macroPitchShifter.process(rvL, rvR, -(2.0f + 10.0f * mSub2) * effMacroAmt, psL, psR);
                    const float dryLpL = static_cast<float>(macroFilterL.process(sigL));
                    const float dryLpR = static_cast<float>(macroFilterR.process(sigR));
                    postMacroL = dryLpL * (1.0f - effMacroAmt * 0.55f) + (rvL * 0.5f + psL * 0.65f) * effMacroAmt;
                    postMacroR = dryLpR * (1.0f - effMacroAmt * 0.55f) + (rvR * 0.5f + psR * 0.65f) * effMacroAmt;
                    break;
                }
            }

            // Apply FX Ducking & Auto Build Width to Macro FX wet delta
            float deltaL = postMacroL - sigL;
            float deltaR = postMacroR - sigR;

            // FX Ducking
            float duckGain = 1.0f;
            if (duckD > 0.005f)
            {
                if (fxDuckMode == params::DuckPump14)
                {
                    const double bFrac = curBeat - std::floor(curBeat);
                    // Classic 1/4-note club pump shape: fast dip at beat start, smooth curve recovery
                    const float pump = static_cast<float>(std::pow(std::clamp(bFrac * 1.45, 0.0, 1.0), 0.72));
                    duckGain = 1.0f - duckD * (1.0f - pump);
                }
                else
                {
                    const float det = (fxDuckMode == params::DuckExtSc && scL != nullptr)
                                          ? std::max(std::abs(scL[i]), std::abs(scR[i]))
                                          : std::max(std::abs(dryL), std::abs(dryR));
                    if (det > duckEnv)
                        duckEnv = det + duckAttCoeff * (duckEnv - det);
                    else
                        duckEnv = det + duckRelCoeff * (duckEnv - det);
                    const float normEnv = std::clamp(duckEnv * 2.8f, 0.0f, 1.0f);
                    duckGain = 1.0f - duckD * normEnv * 0.88f;
                }
                maxDuckGrDb = std::max(maxDuckGrDb, static_cast<float>(-nbundle::dsp::linToDb(std::max(0.05f, duckGain))));
                deltaL *= duckGain;
                deltaR *= duckGain;
            }

            // Auto Build Width (expands stereo width of FX wet tail as Macro builds)
            if (widthD > 0.005f)
            {
                const float midW  = 0.5f * (deltaL + deltaR);
                const float sideW = 0.5f * (deltaL - deltaR) * (1.0f + widthD * effMacroAmt * 0.90f);
                deltaL = midW + sideW;
                deltaR = midW - sideW;
            }

            postMacroL = sigL + deltaL;
            postMacroR = sigR + deltaR;
        }
        else
        {
            macroDelayL[static_cast<size_t>(macroDelayWriteIdx)] *= 0.92f;
            macroDelayR[static_cast<size_t>(macroDelayWriteIdx)] *= 0.92f;
        }
        macroDelayWriteIdx = (macroDelayWriteIdx + 1) % maxDelaySamples;

        // Post-FX Pad Roll mixing
        if (padRouting == params::PadPostFx)
        {
            postMacroL += padBusL;
            postMacroR += padBusR;
        }

        // =====================================================================
        // STAGE 4: EXIT FX (Instant Bail-Out Lever)
        // =====================================================================
        exitBufL[static_cast<size_t>(exitWriteIdx)] = postMacroL;
        exitBufR[static_cast<size_t>(exitWriteIdx)] = postMacroR;

        if (exitActive && !exitWasActive)
        {
            exitWasActive = true;
            exitProgress = 0.0;
            exitReadPos = static_cast<double>(exitWriteIdx);
        }
        else if (!exitActive && exitWasActive)
        {
            exitWasActive = false;
            if (exitAutoRst)
            {
                autoDropResetActive = true;
                pendingAutoReset.store(true, std::memory_order_release);
                syncAutoReset.store(true, std::memory_order_release);
            }
        }

        const double exitEchoDelaySamp = std::clamp(samplesPerBeat * (0.25 + 0.75 * static_cast<double>(exitTimeN)), 64.0, static_cast<double>(maxDelaySamples - 64));
        const float exDelL = readDelayHermite(exitEchoL, exitEchoWriteIdx, exitEchoDelaySamp);
        const float exDelR = readDelayHermite(exitEchoR, exitEchoWriteIdx, exitEchoDelaySamp * 1.01);

        if (!exitActive)
        {
            exitEchoL[static_cast<size_t>(exitEchoWriteIdx)] = postMacroL;
            exitEchoR[static_cast<size_t>(exitEchoWriteIdx)] = postMacroR;
        }
        else
        {
            const float exFb = 0.55f + 0.34f * exitTimeN;
            exitEchoL[static_cast<size_t>(exitEchoWriteIdx)] = exDelL * exFb;
            exitEchoR[static_cast<size_t>(exitEchoWriteIdx)] = exDelR * exFb;
        }
        exitEchoWriteIdx = (exitEchoWriteIdx + 1) % maxDelaySamples;

        float exitOutL = postMacroL;
        float exitOutR = postMacroR;
        const float xfStep = static_cast<float>(1.0 / (0.008 * sr));

        if (exitActive)
        {
            exitCrossfade = std::min(1.0f, exitCrossfade + xfStep);
            const double durSec = 0.18 + 1.82 * static_cast<double>(exitTimeN);
            exitProgress = std::min(1.0, exitProgress + 1.0 / (durSec * sr));

            if (exitMode == params::ExitVinylBrake)
            {
                const double speed = std::pow(1.0 - exitProgress, 1.5);
                exitReadPos += speed;
                const float fade = (exitProgress > 0.92) ? static_cast<float>((1.0 - exitProgress) / 0.08) : 1.0f;
                exitOutL = readBufferHermite(exitBufL, exitReadPos) * fade;
                exitOutR = readBufferHermite(exitBufR, exitReadPos) * fade;
            }
            else if (exitMode == params::ExitBackspin)
            {
                const double speed = -(0.35 + 2.6 * std::pow(1.0 - exitProgress, 0.8));
                exitReadPos += speed;
                const float fade = static_cast<float>(std::pow(1.0 - exitProgress, 0.65));
                exitOutL = readBufferHermite(exitBufL, exitReadPos) * fade;
                exitOutR = readBufferHermite(exitBufR, exitReadPos) * fade;
            }
            else
            {
                exitOutL = exDelL;
                exitOutR = exDelR;
            }
        }
        else
        {
            exitCrossfade = std::max(0.0f, exitCrossfade - xfStep);
            exitProgress = 0.0;
        }

        float wetL = postMacroL * (1.0f - exitCrossfade) + exitOutL * exitCrossfade;
        float wetR = postMacroR * (1.0f - exitCrossfade) + exitOutR * exitCrossfade;
        exitWriteIdx = (exitWriteIdx + 1) % maxDelaySamples;

        // Global Dry/Wet + Optional Riser Sub-Drop Boost + DJ Kill-Dry + Mono Sub (<120 Hz) + Output Gain
        const float subBoostAmt = riserSubBoostAmt.load(std::memory_order_relaxed);
        if (subBoostAmt > 1.0e-4f)
        {
            if (rampRunning)
                riserSubEnv = std::min(1.0, riserSubEnv + 1.0 / (0.04 * sr));
            else
                riserSubEnv *= std::exp(-1.0 / (0.18 * sr));

            if (riserSubEnv > 1.0e-4)
            {
                const double subHz = 36.0 + 58.0 * static_cast<double>(rampShaped);
                riserSubPhase += nbundle::dsp::kTwoPi * subHz / sr;
                if (riserSubPhase >= nbundle::dsp::kTwoPi)
                    riserSubPhase -= nbundle::dsp::kTwoPi;
                const float subSample = static_cast<float>(std::sin(riserSubPhase) * riserSubEnv * static_cast<double>(subBoostAmt) * 0.35);
                wetL += subSample;
                wetR += subSample;
            }
        }

        const bool killDry = killDryMode.load(std::memory_order_relaxed);
        float finalL = killDry ? ((wetL - dryL) * mix * outG) : ((dryL * (1.0f - mix) + wetL * mix) * outG);
        float finalR = killDry ? ((wetR - dryR) * mix * outG) : ((dryR * (1.0f - mix) + wetR * mix) * outG);

        if (monoSubOn && (effMacroAmt > 0.001f || anyBandActive || padActive || exitActive))
        {
            const float mSig = 0.5f * (finalL + finalR);
            const float sSig = static_cast<float>(monoSubSideHpf2.process(monoSubSideHpf1.process(0.5f * (finalL - finalR))));
            finalL = mSig + sSig;
            finalR = mSig - sSig;
        }

        chL[i] = finalL;
        if (numChannels > 1)
            chR[i] = finalR;

        pkOutL = std::max(pkOutL, std::abs(finalL));
        pkOutR = std::max(pkOutR, std::abs(finalR));
        accFxDelta = std::max(accFxDelta, std::abs(wetL - dryL) + std::abs(wetR - dryR));

        waveAccDry = std::max(waveAccDry, 0.5f * (std::abs(dryL) + std::abs(dryR)));
        waveAccWet = std::max(waveAccWet, 0.5f * (std::abs(finalL) + std::abs(finalR)));
        if (++waveDecimCounter >= 256)
        {
            waveDecimCounter = 0;
            const int wp = waveWritePos.load(std::memory_order_relaxed);
            waveDry[static_cast<size_t>(wp)].store(waveAccDry, std::memory_order_relaxed);
            waveWet[static_cast<size_t>(wp)].store(waveAccWet, std::memory_order_relaxed);
            waveWritePos.store((wp + 1) % kWaveHistorySize, std::memory_order_relaxed);
            waveAccDry = 0.0f;
            waveAccWet = 0.0f;
        }
    }

    // Update atomic meters
    meterInDbL.store(static_cast<float>(nbundle::dsp::linToDb(pkInL)), std::memory_order_relaxed);
    meterInDbR.store(static_cast<float>(nbundle::dsp::linToDb(pkInR)), std::memory_order_relaxed);
    meterOutDbL.store(static_cast<float>(nbundle::dsp::linToDb(pkOutL)), std::memory_order_relaxed);
    meterOutDbR.store(static_cast<float>(nbundle::dsp::linToDb(pkOutR)), std::memory_order_relaxed);
    meterFxActivity.store(std::clamp(accFxDelta * 14.0f, 0.0f, 24.0f), std::memory_order_relaxed);
    meterDuckGrDb.store(std::clamp(maxDuckGrDb, 0.0f, 24.0f), std::memory_order_relaxed);

    meterBandLow.store(std::clamp(accBandLow, 0.0f, 1.5f), std::memory_order_relaxed);
    meterBandMid.store(std::clamp(accBandMid, 0.0f, 1.5f), std::memory_order_relaxed);
    meterBandHigh.store(std::clamp(accBandHigh, 0.0f, 1.5f), std::memory_order_relaxed);

    const double beatFrac = internalBeatPhase - std::floor(internalBeatPhase);
    meterBeatPhase.store(static_cast<float>(beatFrac), std::memory_order_relaxed);
    meterOverdubStep.store(std::max(0, lastOverdubStep), std::memory_order_relaxed);
    meterExitActive.store(latestExitAct, std::memory_order_relaxed);
    meterExitProgress.store(static_cast<float>(exitProgress), std::memory_order_relaxed);
    meterRampActive.store(rampRunning, std::memory_order_relaxed);
    meterRampProgress.store(rampRunning ? static_cast<float>(std::clamp(rampElapsedBeats / rampTotalBeats, 0.0, 1.0)) : 0.0f, std::memory_order_relaxed);
    meterPadTriggered.store(latestPadAct, std::memory_order_relaxed);
    meterActivePadDiv.store(latestPadDiv, std::memory_order_relaxed);
    audioProcessEpoch.fetch_add(1, std::memory_order_release);
}

MeterSnapshot Processor::getMeters() const noexcept
{
    MeterSnapshot m;
    m.inDbL         = meterInDbL.load(std::memory_order_relaxed);
    m.inDbR         = meterInDbR.load(std::memory_order_relaxed);
    m.outDbL        = meterOutDbL.load(std::memory_order_relaxed);
    m.outDbR        = meterOutDbR.load(std::memory_order_relaxed);
    m.fxActivity    = meterFxActivity.load(std::memory_order_relaxed);
    m.duckGrDb      = meterDuckGrDb.load(std::memory_order_relaxed);
    m.bandLevelLow  = meterBandLow.load(std::memory_order_relaxed);
    m.bandLevelMid  = meterBandMid.load(std::memory_order_relaxed);
    m.bandLevelHigh = meterBandHigh.load(std::memory_order_relaxed);
    m.beatPhase     = meterBeatPhase.load(std::memory_order_relaxed);
    m.overdubStep   = meterOverdubStep.load(std::memory_order_relaxed);
    m.overdubCount  = meterOverdubCount.load(std::memory_order_relaxed);
    m.exitActive    = meterExitActive.load(std::memory_order_relaxed);
    m.exitProgress  = meterExitProgress.load(std::memory_order_relaxed);
    m.rampActive    = meterRampActive.load(std::memory_order_relaxed);
    m.rampProgress  = meterRampProgress.load(std::memory_order_relaxed);
    m.freezeActive  = meterFreezeActive.load(std::memory_order_relaxed);
    m.padTriggered  = meterPadTriggered.load(std::memory_order_relaxed);
    m.activePadDiv  = meterActivePadDiv.load(std::memory_order_relaxed);
    m.effectiveBpm  = meterEffectiveBpm.load(std::memory_order_relaxed);
    return m;
}

void Processor::copyWaveHistory(std::array<float, kWaveHistorySize>& dstDry,
                                std::array<float, kWaveHistorySize>& dstWet) const noexcept
{
    const int wp = waveWritePos.load(std::memory_order_relaxed);
    for (int i = 0; i < kWaveHistorySize; ++i)
    {
        const int idx = (wp + i) % kWaveHistorySize;
        dstDry[static_cast<size_t>(i)] = waveDry[static_cast<size_t>(idx)].load(std::memory_order_relaxed);
        dstWet[static_cast<size_t>(i)] = waveWet[static_cast<size_t>(idx)].load(std::memory_order_relaxed);
    }
}

void Processor::copyOverdubMask(std::array<uint8_t, kOverdubSteps>& dst) const noexcept
{
    for (int i = 0; i < kOverdubSteps; ++i)
        dst[static_cast<size_t>(i)] = overdubMaskAtomic[static_cast<size_t>(i)].load(std::memory_order_relaxed);
}
} // namespace NStageFX

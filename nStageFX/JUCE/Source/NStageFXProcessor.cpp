#include "NStageFXProcessor.h"
#include <algorithm>
#include <cmath>

namespace NStageFX
{
namespace
{
inline float readDelayLinear(const std::vector<float>& buf, int writeIdx, double delaySamples) noexcept
{
    const int size = static_cast<int>(buf.size());
    if (size <= 2)
        return 0.0f;
    const double clamped = std::clamp(delaySamples, 1.0, static_cast<double>(size - 2));
    double rpos = static_cast<double>(writeIdx) - clamped;
    while (rpos < 0.0)
        rpos += static_cast<double>(size);
    const int i0 = static_cast<int>(rpos) % size;
    const int i1 = (i0 + 1) % size;
    const float frac = static_cast<float>(rpos - std::floor(rpos));
    return buf[static_cast<size_t>(i0)] + frac * (buf[static_cast<size_t>(i1)] - buf[static_cast<size_t>(i0)]);
}

inline float readBufferAt(const std::vector<float>& buf, double pos) noexcept
{
    const int size = static_cast<int>(buf.size());
    if (size <= 2)
        return 0.0f;
    double wrapped = std::fmod(pos, static_cast<double>(size));
    if (wrapped < 0.0)
        wrapped += static_cast<double>(size);
    const int i0 = static_cast<int>(wrapped) % size;
    const int i1 = (i0 + 1) % size;
    const float frac = static_cast<float>(wrapped - std::floor(wrapped));
    return buf[static_cast<size_t>(i0)] + frac * (buf[static_cast<size_t>(i1)] - buf[static_cast<size_t>(i0)]);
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

    // 3-band Linkwitz-Riley 4th-order crossover (250 Hz & 2800 Hz)
    constexpr double kLowXo   = 250.0;
    constexpr double kHighXo  = 2800.0;
    constexpr double kButterQ = 0.70710678;

    xoLow1L.setLowpass(sr, kLowXo, kButterQ);
    xoLow2L.setLowpass(sr, kLowXo, kButterQ);
    xoLow1R.setLowpass(sr, kLowXo, kButterQ);
    xoLow2R.setLowpass(sr, kLowXo, kButterQ);

    xoHigh1L.setHighpass(sr, kHighXo, kButterQ);
    xoHigh2L.setHighpass(sr, kHighXo, kButterQ);
    xoHigh1R.setHighpass(sr, kHighXo, kButterQ);
    xoHigh2R.setHighpass(sr, kHighXo, kButterQ);

    xoMidHp1L.setHighpass(sr, kLowXo, kButterQ);
    xoMidHp2L.setHighpass(sr, kLowXo, kButterQ);
    xoMidHp1R.setHighpass(sr, kLowXo, kButterQ);
    xoMidHp2R.setHighpass(sr, kLowXo, kButterQ);
    xoMidLp1L.setLowpass(sr, kHighXo, kButterQ);
    xoMidLp2L.setLowpass(sr, kHighXo, kButterQ);
    xoMidLp1R.setLowpass(sr, kHighXo, kButterQ);
    xoMidLp2R.setLowpass(sr, kHighXo, kButterQ);

    // Mono Sub 120 Hz side-channel HPF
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

    xoLow1L.reset(); xoLow2L.reset(); xoLow1R.reset(); xoLow2R.reset();
    xoHigh1L.reset(); xoHigh2L.reset(); xoHigh1R.reset(); xoHigh2R.reset();
    xoMidHp1L.reset(); xoMidHp2L.reset(); xoMidHp1R.reset(); xoMidHp2R.reset();
    xoMidLp1L.reset(); xoMidLp2L.reset(); xoMidLp1R.reset(); xoMidLp2R.reset();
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

    for (auto& v : padVoices)
        v.active = false;

    rampRunning = false;
    rampWasTriggered = false;
    rampElapsedBeats = 0.0;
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

void Processor::synthesizeFactoryDrums(double sampleRate)
{
    const juce::SpinLock::ScopedLockType lock(sampleLock);

    uint32_t seed = 0x51a9e773u;
    auto randFloat = [&]() -> float
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<int32_t>(seed)) * (1.0f / 2147483648.0f);
    };

    // 0: KICK
    {
        const int len = static_cast<int>(sampleRate * 0.38);
        auto& bank = factoryBanks[0];
        bank.name = "SYNTH KICK";
        bank.isCustom = false;
        bank.left.resize(static_cast<size_t>(len));
        bank.right.resize(static_cast<size_t>(len));

        double phase = 0.0;
        for (int i = 0; i < len; ++i)
        {
            const double t = static_cast<double>(i) / sampleRate;
            const double freq = 48.0 + 135.0 * std::exp(-t / 0.022) + 220.0 * std::exp(-t / 0.003);
            phase += nbundle::dsp::kTwoPi * freq / sampleRate;
            const double ampEnv = std::exp(-t / 0.135) * (1.0 - std::exp(-t / 0.0008));
            const double click = std::exp(-t / 0.0022) * randFloat() * 0.35;
            const float s = static_cast<float>(std::tanh((std::sin(phase) * 1.35 + click) * ampEnv) * 0.92);
            bank.left[static_cast<size_t>(i)] = s;
            bank.right[static_cast<size_t>(i)] = s;
        }
    }

    // 1: SNARE
    {
        const int len = static_cast<int>(sampleRate * 0.24);
        auto& bank = factoryBanks[1];
        bank.name = "SYNTH SNARE";
        bank.isCustom = false;
        bank.left.resize(static_cast<size_t>(len));
        bank.right.resize(static_cast<size_t>(len));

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
            bank.left[static_cast<size_t>(i)]  = static_cast<float>(std::tanh(body + nL + snap) * 0.85);
            bank.right[static_cast<size_t>(i)] = static_cast<float>(std::tanh(body + nR + snap) * 0.85);
        }
    }

    // 2: CLAP
    {
        const int len = static_cast<int>(sampleRate * 0.22);
        auto& bank = factoryBanks[2];
        bank.name = "SYNTH CLAP";
        bank.isCustom = false;
        bank.left.resize(static_cast<size_t>(len));
        bank.right.resize(static_cast<size_t>(len));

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
            bank.left[static_cast<size_t>(i)]  = static_cast<float>(std::tanh(nL) * 0.82);
            bank.right[static_cast<size_t>(i)] = static_cast<float>(std::tanh(nR) * 0.82);
        }
    }

    // 3: HI-HAT
    {
        const int len = static_cast<int>(sampleRate * 0.11);
        auto& bank = factoryBanks[3];
        bank.name = "SYNTH HAT";
        bank.isCustom = false;
        bank.left.resize(static_cast<size_t>(len));
        bank.right.resize(static_cast<size_t>(len));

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
            bank.left[static_cast<size_t>(i)]  = static_cast<float>(std::tanh(sL * 1.5) * 0.72);
            bank.right[static_cast<size_t>(i)] = static_cast<float>(std::tanh(sR * 1.5) * 0.72);
        }
    }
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

    StereoSampleBank bank;
    bank.name = name;
    bank.isCustom = true;
    bank.left.resize(static_cast<size_t>(dstLen));
    bank.right.resize(static_cast<size_t>(dstLen));

    const float* srcL = sampleData.getReadPointer(0);
    const float* srcR = sampleData.getNumChannels() > 1 ? sampleData.getReadPointer(1) : srcL;

    float peak = 0.0001f;
    for (int i = 0; i < dstLen; ++i)
    {
        const double sp = static_cast<double>(i) * ratio;
        const int i0 = std::clamp(static_cast<int>(sp), 0, srcLen - 1);
        const int i1 = std::min(i0 + 1, srcLen - 1);
        const float frac = static_cast<float>(sp - std::floor(sp));
        const float l = srcL[i0] + frac * (srcL[i1] - srcL[i0]);
        const float r = srcR[i0] + frac * (srcR[i1] - srcR[i0]);
        bank.left[static_cast<size_t>(i)] = l;
        bank.right[static_cast<size_t>(i)] = r;
        peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
    }

    if (peak > 1.0f)
    {
        const float norm = 0.95f / peak;
        for (int i = 0; i < dstLen; ++i)
        {
            bank.left[static_cast<size_t>(i)] *= norm;
            bank.right[static_cast<size_t>(i)] *= norm;
        }
    }

    const juce::SpinLock::ScopedLockType lock(sampleLock);
    customBanks[static_cast<size_t>(slotIndex)] = std::move(bank);
    return true;
}

void Processor::clearCustomSample(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= 4)
        return;
    const juce::SpinLock::ScopedLockType lock(sampleLock);
    customBanks[static_cast<size_t>(slotIndex)] = StereoSampleBank {};
}

juce::String Processor::getSlotSampleName(int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= 4)
        return "INPUT ROLL";
    const juce::SpinLock::ScopedLockType lock(sampleLock);
    if (customBanks[static_cast<size_t>(slotIndex)].isCustom)
        return customBanks[static_cast<size_t>(slotIndex)].name;
    return factoryBanks[static_cast<size_t>(slotIndex)].name;
}

bool Processor::hasCustomSample(int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= 4)
        return false;
    const juce::SpinLock::ScopedLockType lock(sampleLock);
    return customBanks[static_cast<size_t>(slotIndex)].isCustom;
}

void Processor::clearOverdub()
{
    clearOverdubFlag.store(true, std::memory_order_release);
}

void Processor::panicClear()
{
    panicClearFlag.store(true, std::memory_order_release);
}

void Processor::triggerPadVoice(int slot, float pitchSt, bool reverse, float gain, float decayNorm)
{
    if (slot < 0 || slot >= 4)
        return;

    const auto& bank = customBanks[static_cast<size_t>(slot)].isCustom
        ? customBanks[static_cast<size_t>(slot)]
        : factoryBanks[static_cast<size_t>(slot)];
    if (bank.left.empty())
        return;

    PadVoice* chosen = &padVoices[0];
    for (auto& v : padVoices)
    {
        if (!v.active)
        {
            chosen = &v;
            break;
        }
    }

    chosen->active = true;
    chosen->slot = slot;
    chosen->reverse = reverse;
    chosen->step = std::pow(2.0, static_cast<double>(pitchSt) / 12.0);
    chosen->readPos = reverse ? static_cast<double>(bank.left.size() - 1) : 0.0;
    chosen->gain = gain;
    chosen->ageSamples = 0;
    chosen->envGain = 1.0f;

    // Decay shaper: 1.0 = full natural sample, 0.1 = ultra-tight 25 ms decay for 1/32 rolls
    if (decayNorm >= 0.99f)
    {
        chosen->decayCoeff = 1.0f;
    }
    else
    {
        const double decaySec = 0.025 + 0.45 * static_cast<double>(decayNorm * decayNorm);
        chosen->decayCoeff = static_cast<float>(std::exp(-1.0 / (decaySec * sr)));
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

    if (panicClearFlag.exchange(false, std::memory_order_acq_rel))
        reset();

    if (clearOverdubFlag.exchange(false, std::memory_order_acq_rel))
    {
        for (int s = 0; s < kOverdubSteps; ++s)
        {
            overdubPattern[static_cast<size_t>(s)] = OverdubStepData {};
            overdubMaskAtomic[static_cast<size_t>(s)].store(0, std::memory_order_relaxed);
        }
        meterOverdubCount.store(0, std::memory_order_relaxed);
    }

    // MIDI Map:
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
            }
            else if (note == 41)
            {
                midiExitHeld = true;
            }
            else if (note == 42)
            {
                midiRampTriggerPulse = true;
            }
            else if (note == 43)
            {
                pendingMidiFreezeToggle.store(true, std::memory_order_release);
            }
            else if (note >= 44 && note <= 47)
            {
                pendingMidiSnapshot.store(note - 44, std::memory_order_release);
            }
            else if (note >= 48 && note <= 72)
            {
                midiChromaticHeld = true;
                midiChromaticOffsetSt = static_cast<float>(note - 60);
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

    // Load parameters
    const bool power       = nbundle::dsp::loadBool(apvts, params::kPower, true);
    const bool quantize    = nbundle::dsp::loadBool(apvts, params::kQuantize, true);
    const bool bpmSync     = nbundle::dsp::loadBool(apvts, params::kBpmSync, true);
    const double manualBpm = static_cast<double>(nbundle::dsp::loadFloat(apvts, params::kManualBpm, 128.0f));
    const double bpm       = std::clamp(bpmSync ? hostBpm : manualBpm, 40.0, 240.0);
    meterEffectiveBpm.store(bpm, std::memory_order_relaxed);

    const float inGainLin   = static_cast<float>(nbundle::dsp::dbToLin(nbundle::dsp::loadFloat(apvts, params::kInputGain, 0.0f)));
    const float outGainLin  = static_cast<float>(nbundle::dsp::dbToLin(nbundle::dsp::loadFloat(apvts, params::kOutputGain, 0.0f)));
    const float mixTarget   = nbundle::dsp::loadFloat(apvts, params::kMix, 100.0f) * 0.01f;
    const bool monoSubOn    = nbundle::dsp::loadBool(apvts, params::kMonoSub, true);
    const float buildWidthT = nbundle::dsp::loadFloat(apvts, params::kBuildWidth, 35.0f) * 0.01f;
    const float fxDuckT     = nbundle::dsp::loadFloat(apvts, params::kFxDuck, 25.0f) * 0.01f;
    const int fxDuckMode    = std::clamp(nbundle::dsp::loadInt(apvts, params::kFxDuckMode, 0), 0, params::kDuckModeCount - 1);

    const bool macroOn     = nbundle::dsp::loadBool(apvts, params::kMacroOn, true);
    const int macroMode    = std::clamp(nbundle::dsp::loadInt(apvts, params::kMacroMode, 3), 0, params::kMacroModeCount - 1);
    const float macroAmtB  = macroOn ? (nbundle::dsp::loadFloat(apvts, params::kMacroAmount, 0.0f) * 0.01f) : 0.0f;
    const float macroSub1T = nbundle::dsp::loadFloat(apvts, params::kMacroSub1, 50.0f) * 0.01f;
    const float macroSub2T = nbundle::dsp::loadFloat(apvts, params::kMacroSub2, 50.0f) * 0.01f;
    const bool macroFreeze = nbundle::dsp::loadBool(apvts, params::kMacroFreeze, false);

    const bool rampTrigParam = nbundle::dsp::loadBool(apvts, params::kRampTrigger, false);
    const int rampBarsIdx    = std::clamp(nbundle::dsp::loadInt(apvts, params::kRampBars, 1), 0, params::kRampBarsCount - 1);
    const double rampTotalBeats = params::kRampBarsBeats[static_cast<size_t>(rampBarsIdx)];
    const int rampCurveIdx   = std::clamp(nbundle::dsp::loadInt(apvts, params::kRampCurve, 1), 0, params::kRampCurveCount - 1);
    const bool rampAutoDrop  = nbundle::dsp::loadBool(apvts, params::kRampAutoDrop, true);
    const bool rampPadRoll   = nbundle::dsp::loadBool(apvts, params::kRampPadRoll, true);

    const bool bandOn      = nbundle::dsp::loadBool(apvts, params::kBandOn, true);
    const int bandMode     = std::clamp(nbundle::dsp::loadInt(apvts, params::kBandMode, 0), 0, params::kBandModeCount - 1);
    const float bandLowB   = bandOn ? (nbundle::dsp::loadFloat(apvts, params::kBandLow, 0.0f) * 0.01f) : 0.0f;
    const float bandMidT   = bandOn ? (nbundle::dsp::loadFloat(apvts, params::kBandMid, 0.0f) * 0.01f) : 0.0f;
    const float bandHighT  = bandOn ? (nbundle::dsp::loadFloat(apvts, params::kBandHigh, 0.0f) * 0.01f) : 0.0f;
    const float bandSubT   = nbundle::dsp::loadFloat(apvts, params::kBandSub, 50.0f) * 0.01f;

    const int padSlotParam  = std::clamp(nbundle::dsp::loadInt(apvts, params::kPadSlot, 1), 0, params::kPadSlotCount - 1);
    const int padSlot       = midiPadHeld ? midiPadSlot : padSlotParam;
    const bool padUserAct   = nbundle::dsp::loadBool(apvts, params::kPadActive, false)
                           || nbundle::dsp::loadBool(apvts, params::kPadHold, false)
                           || midiPadHeld || midiChromaticHeld;
    const float padPosPctB  = nbundle::dsp::loadFloat(apvts, params::kPadPos, 55.0f);
    const float padPitchB   = nbundle::dsp::loadFloat(apvts, params::kPadPitch, 0.0f)
                           + (midiChromaticHeld ? midiChromaticOffsetSt : 0.0f);
    const float padDecayN   = std::clamp(nbundle::dsp::loadFloat(apvts, params::kPadDecay, 100.0f) * 0.01f, 0.1f, 1.0f);
    const float padToneB    = nbundle::dsp::loadFloat(apvts, params::kPadTone, 0.0f) * 0.01f;
    const float padLevelT   = nbundle::dsp::loadFloat(apvts, params::kPadLevel, 80.0f) * 0.01f;
    const int padRouting    = std::clamp(nbundle::dsp::loadInt(apvts, params::kPadRouting, 0), 0, params::kPadRoutingCount - 1);
    const bool padOverdub   = nbundle::dsp::loadBool(apvts, params::kPadOverdub, false);
    const bool padReverse   = nbundle::dsp::loadBool(apvts, params::kPadReverse, false);

    const int exitMode      = std::clamp(nbundle::dsp::loadInt(apvts, params::kExitMode, 0), 0, params::kExitModeCount - 1);
    const bool exitUserAct  = nbundle::dsp::loadBool(apvts, params::kExitTrigger, false) || midiExitHeld;
    const float exitTimeN   = nbundle::dsp::loadFloat(apvts, params::kExitTime, 50.0f) * 0.01f;
    const bool exitAutoRst  = nbundle::dsp::loadBool(apvts, params::kExitAutoReset, true);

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

    // Precompute block-rate Macro Filter coefficients
    {
        const float m = static_cast<float>(smMacroAmt.value);
        const float s2 = static_cast<float>(smMacroSub2.value);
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
    }

    const juce::SpinLock::ScopedTryLockType sampleTryLock(sampleLock);
    const bool canReadSamples = sampleTryLock.isLocked();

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
                if (rampAutoDrop)
                    pendingAutoReset.store(true, std::memory_order_release);
            }
        }

        const float effMacroTarget = rampRunning ? std::max(macroAmtB, rampShaped) : macroAmtB;
        const float effBandLowT    = (rampRunning && bandMode == params::BandCutAdd)
                                        ? std::min(bandLowB, -0.75f * rampShaped)
                                        : bandLowB;

        const float mAmt   = static_cast<float>(smMacroAmt.next(effMacroTarget));
        const float mSub1  = static_cast<float>(smMacroSub1.next(macroSub1T));
        const float mSub2  = static_cast<float>(smMacroSub2.next(macroSub2T));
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
        bool firePad = false;
        if (padActive && padSlot < 4)
        {
            if (quantize)
            {
                const int64_t prevSlot = static_cast<int64_t>(std::floor(prevBeat / padDivBeats));
                const int64_t curSlot  = static_cast<int64_t>(std::floor(curBeat / padDivBeats));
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
                    overdubMaskAtomic[static_cast<size_t>(curStep)].store(1, std::memory_order_relaxed);

                    int cnt = 0;
                    for (int s = 0; s < kOverdubSteps; ++s)
                        if (overdubPattern[static_cast<size_t>(s)].active) ++cnt;
                    meterOverdubCount.store(cnt, std::memory_order_relaxed);
                }
                else
                {
                    const auto& step = overdubPattern[static_cast<size_t>(curStep)];
                    if (step.active && canReadSamples)
                        triggerPadVoice(step.slot, step.pitchSt, step.reverse, pLvl, padDecayN);
                }
            }
        }

        if (firePad && canReadSamples)
            triggerPadVoice(padSlot, effPadPitch, padReverse, pLvl, padDecayN);

        float padBusL = 0.0f, padBusR = 0.0f;
        if (canReadSamples)
        {
            for (auto& v : padVoices)
            {
                if (!v.active) continue;
                const auto& bank = customBanks[static_cast<size_t>(v.slot)].isCustom
                    ? customBanks[static_cast<size_t>(v.slot)]
                    : factoryBanks[static_cast<size_t>(v.slot)];
                const int len = static_cast<int>(bank.left.size());
                if (len <= 1) { v.active = false; continue; }

                const int i0 = static_cast<int>(v.readPos);
                if (i0 < 0 || i0 >= len) { v.active = false; continue; }
                const int i1 = std::min(i0 + 1, len - 1);
                const float frac = static_cast<float>(v.readPos - std::floor(v.readPos));
                const float sL = bank.left[static_cast<size_t>(i0)] + frac * (bank.left[static_cast<size_t>(i1)] - bank.left[static_cast<size_t>(i0)]);
                const float sR = bank.right[static_cast<size_t>(i0)] + frac * (bank.right[static_cast<size_t>(i1)] - bank.right[static_cast<size_t>(i0)]);

                padBusL += sL * v.gain * v.envGain;
                padBusR += sR * v.gain * v.envGain;

                v.envGain *= v.decayCoeff;
                v.readPos += v.reverse ? -v.step : v.step;
                if (v.readPos < 0.0 || v.readPos >= static_cast<double>(len - 1) || v.envGain < 0.0005f)
                    v.active = false;
            }
            padBusL = static_cast<float>(padToneFiltL.process(padBusL));
            padBusR = static_cast<float>(padToneFiltR.process(padBusR));
        }

        float sigL = dryL;
        float sigR = dryR;

        if (padRouting == params::PadPreFx)
        {
            sigL += padBusL;
            sigR += padBusR;
        }

        // Input Roll (Slot 4)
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
            const float rL = readBufferAt(inRollL, readIdx);
            const float rR = readBufferAt(inRollR, readIdx);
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
        // STAGE 2: BAND FX (3-Band LR4 Isolator / Chop-Roll / Gate-Drive)
        // =====================================================================
        const bool anyBandActive = (std::abs(bLow) > 0.002f || std::abs(bMid) > 0.002f || std::abs(bHigh) > 0.002f);
        float lowL = static_cast<float>(xoLow2L.process(xoLow1L.process(sigL)));
        float lowR = static_cast<float>(xoLow2R.process(xoLow1R.process(sigR)));
        float highL = static_cast<float>(xoHigh2L.process(xoHigh1L.process(sigL)));
        float highR = static_cast<float>(xoHigh2R.process(xoHigh1R.process(sigR)));
        float midL = static_cast<float>(xoMidLp2L.process(xoMidLp1L.process(xoMidHp2L.process(xoMidHp1L.process(sigL)))));
        float midR = static_cast<float>(xoMidLp2R.process(xoMidLp1R.process(xoMidHp2R.process(xoMidHp1R.process(sigR)))));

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

            const float delL = readDelayLinear(macroDelayL, macroDelayWriteIdx, macroDelayReadSmooth);
            const float delR = readDelayLinear(macroDelayR, macroDelayWriteIdx, macroDelayReadSmooth * (1.0 + 0.015 * static_cast<double>(mSub2)));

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
                pendingAutoReset.store(true, std::memory_order_release);
        }

        const double exitEchoDelaySamp = std::clamp(samplesPerBeat * (0.25 + 0.75 * static_cast<double>(exitTimeN)), 64.0, static_cast<double>(maxDelaySamples - 64));
        const float exDelL = readDelayLinear(exitEchoL, exitEchoWriteIdx, exitEchoDelaySamp);
        const float exDelR = readDelayLinear(exitEchoR, exitEchoWriteIdx, exitEchoDelaySamp * 1.01);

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
                exitOutL = readBufferAt(exitBufL, exitReadPos) * fade;
                exitOutR = readBufferAt(exitBufR, exitReadPos) * fade;
            }
            else if (exitMode == params::ExitBackspin)
            {
                const double speed = -(0.35 + 2.6 * std::pow(1.0 - exitProgress, 0.8));
                exitReadPos += speed;
                const float fade = static_cast<float>(std::pow(1.0 - exitProgress, 0.65));
                exitOutL = readBufferAt(exitBufL, exitReadPos) * fade;
                exitOutR = readBufferAt(exitBufR, exitReadPos) * fade;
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

        // Global Dry/Wet + Mono Sub (<120 Hz side HPF) + Output Gain
        float finalL = (dryL * (1.0f - mix) + wetL * mix) * outG;
        float finalR = (dryR * (1.0f - mix) + wetR * mix) * outG;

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

#include "NSatProcessor.h"
#include <algorithm>
#include <cmath>

namespace NSat
{
namespace
{
inline double hermite4(double y0, double y1, double y2, double y3, double t) noexcept
{
    const double c0 = y1;
    const double c1 = 0.5 * (y2 - y0);
    const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

inline void setAllpass2(nbundle::dsp::Biquad64& ap, double sr, double freqHz) noexcept
{
    const double fs = std::max(8000.0, sr);
    const double fc = std::clamp(freqHz, 10.0, fs * 0.45);
    const double w0 = nbundle::dsp::kTwoPi * fc / fs;
    const double cw = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * 0.70710678);
    const double inv = 1.0 / (1.0 + alpha);
    ap.b0 = (1.0 - alpha) * inv;
    ap.b1 = (-2.0 * cw) * inv;
    ap.b2 = (1.0 + alpha) * inv;
    ap.a1 = ap.b1;
    ap.a2 = ap.b0;
}

inline int resolveBandModel(int choice, int globalModel) noexcept
{
    if (choice <= 0)
        return globalModel;
    return std::clamp(choice - 1, 0, params::kModelCount - 1);
}
} // namespace

double Processor::evalTransferCurve(int modelIdx, double x, double drive01, double biasNorm) noexcept
{
    const double d = std::clamp(drive01, 0.0, 1.0);
    const double b = std::clamp(biasNorm, -1.0, 1.0);
    if (d <= 1.0e-5)
        return x;

    // Drive gain scaling per model
    switch (modelIdx)
    {
        case 0: // TAPE 15: warm, early soft saturation
        {
            const double pre = 1.0 + d * 4.5;
            const double biasOff = b * 0.42 * d;
            const double tb = std::tanh(biasOff);
            const double y = (std::tanh(x * pre + biasOff) - tb) / std::max(0.35, std::tanh(pre));
            return x * (1.0 - d) + y * d;
        }
        case 1: // TAPE 30: cleaner, higher headroom mastering tape
        {
            const double pre = 1.0 + d * 3.0;
            const double biasOff = b * 0.25 * d;
            const double tb = std::tanh(biasOff);
            const double y = (std::tanh(x * pre + biasOff) - tb) / std::max(0.45, std::tanh(pre));
            return x * (1.0 - d) + y * d;
        }
        case 2: // TRIODE: smooth C-infinity asymmetric class-A tube warmth (even harmonics)
        {
            const double pre = 1.0 + d * 5.2;
            const double asym = (0.28 + b * 0.45) * d;
            const double tb = std::tanh(asym);
            const double u = x * pre;
            const double v = u + 0.11 * (std::sqrt(u * u + 0.25) - 0.5);
            const double shaped = std::tanh(v + asym) - tb;
            const double norm = std::max(0.40, std::tanh(pre));
            return x * (1.0 - d) + (shaped / norm) * d;
        }
        case 3: // PENTODE: aggressive steeper knee, odd-harmonic crunch
        {
            const double pre = 1.0 + d * 8.5;
            const double biasOff = b * 0.35 * d;
            const double tb = std::tanh(biasOff);
            const double u = x * pre;
            const double y = (std::tanh(u + 0.22 * u * u * u / (1.0 + u * u) + biasOff) - tb) / std::max(0.5, std::tanh(pre));
            return x * (1.0 - d) + y * d;
        }
        case 4: // XFMR: iron-core transformer dense saturation
        {
            const double pre = 1.0 + d * 5.8;
            const double biasOff = b * 0.32 * d;
            constexpr double invHalfPi = 2.0 / nbundle::dsp::kPi;
            const double fb = std::atan(biasOff);
            const double y = ((std::atan(x * pre + biasOff) - fb) * invHalfPi) / std::max(0.35, std::atan(pre) * invHalfPi);
            return x * (1.0 - d) + y * d;
        }
        case 5: // SOFT CLIP: smooth punchy soft clipper
        {
            const double pre = 1.0 + d * 6.5;
            const double biasOff = b * 0.30 * d;
            constexpr double invHalfPi = 2.0 / nbundle::dsp::kPi;
            const double fb = std::atan(biasOff);
            const double y = (std::atan(x * pre + biasOff) - fb) * invHalfPi;
            return x * (1.0 - d) + y * d;
        }
        case 6: // HARD CLIP: aggressive ceiling clip
        default:
        {
            const double pre = 1.0 + d * 7.5;
            const double biasOff = b * 0.25 * d;
            const double fb = std::clamp(biasOff, -1.0, 1.0);
            const double y = std::clamp(x * pre + biasOff, -1.0, 1.0) - fb;
            return x * (1.0 - d) + y * d;
        }
    }
}

double Processor::processShaper(BandShaper& sh, int modelIdx, double x, double drive01, double biasNorm, double sag01, double envDriveNorm, double osSr) noexcept
{
    const double absX = std::abs(x);
    sh.sagEnv  += ((absX > sh.sagEnv) ? sh.sagAtt : sh.sagRel) * (absX - sh.sagEnv);
    sh.fastEnv += sh.fastCoeff * (absX - sh.fastEnv);
    sh.slowEnv += sh.slowCoeff * (absX - sh.slowEnv);

    const double d = std::clamp(drive01, 0.0, 1.0);
    const double b = std::clamp(biasNorm, -1.0, 1.0);
    if (d <= 1.0e-5)
        return x;

    const double s = std::clamp(sag01, 0.0, 1.0);
    double sagGain = 1.0;
    double effBias = b;
    double effDrive = d;
    if (s > 1.0e-5)
    {
        const double env = std::min(sh.sagEnv, 2.5);
        sagGain = 1.0 / (1.0 + s * env * 1.15);
        effBias = std::clamp(b + s * std::min(env, 1.5) * 0.28, -1.0, 1.0);
        effDrive = std::clamp(d + s * std::min(env, 1.2) * 0.12 * (1.0 - d), 0.0, 1.0);
    }

    // Bipolar Dynamic Drive (fast/slow differential transient vs sustain detector)
    // Positive: pushes extra saturation on transients; Negative: ducks transients & warms sustain/tails
    const double ed = std::clamp(envDriveNorm, -1.0, 1.0);
    if (std::abs(ed) > 1.0e-5)
    {
        const double diff = sh.fastEnv - sh.slowEnv;
        const double transAmt = std::clamp(diff / (sh.slowEnv + 0.05), 0.0, 1.5);
        const double sigGate = std::clamp(sh.fastEnv * 4.0, 0.0, 1.0);
        const double transSig = std::min(1.0, transAmt * sigGate);
        const double sustSig = std::clamp(sh.slowEnv * 3.0, 0.0, 1.0) * (1.0 - std::min(1.0, transSig * 1.2));

        if (ed > 0.0)
        {
            effDrive = std::clamp(effDrive + ed * (0.55 * transSig), 0.0, 1.0);
        }
        else
        {
            const double negEd = -ed;
            effDrive = std::clamp(effDrive * (1.0 - 0.72 * negEd * transSig) + negEd * (0.42 * sustSig), 0.0, 1.0);
        }
    }

    const double safeSr = std::max(8000.0, osSr);
    double y = x;
    switch (modelIdx)
    {
        case 0: // TAPE 15: NAB pre/de-emphasis + 64-bit magnetic hysteresis + flux-coupled HF self-erasure + 60 Hz head bump
        {
            sh.updateTapeFilters(0, safeSr);
            const double pre = 1.0 + effDrive * 4.5;
            const double biasOff = effBias * 0.42 * effDrive;
            const double xEmph = sh.tapePreEmph.process(x);

            // Unconditionally stable 64-bit magnetic flux & hysteresis remanence loop
            const double xClamped = std::clamp(x, -4.0, 4.0);
            sh.fluxState += sh.fluxCoeff * (xClamped - sh.fluxState);
            const double hystField = xEmph * pre + (0.24 * effDrive) * sh.hystState + (0.14 * effDrive * pre) * sh.fluxState;
            const double hystTarget = std::tanh(std::clamp(hystField, -12.0, 12.0));
            sh.hystState += sh.hystCoeff * (hystTarget - sh.hystState);

            const double coreIn = xEmph * pre + (0.22 * effDrive) * sh.hystState + (0.12 * effDrive * pre) * sh.fluxState;
            const double satRaw = sh.tanhShaper.process(coreIn, biasOff) / std::max(0.35, std::tanh(pre));
            const double satDeEmph = sh.tapeDeEmph.process(satRaw);

            // Level-dependent HF self-erasure: loud low-mid flux dynamically kisses high frequencies
            const double fluxMag = std::min(1.5, std::abs(sh.fluxState));
            const double fc = std::clamp(18500.0 - effDrive * (5500.0 + 5200.0 * fluxMag), 3200.0, safeSr * 0.45);
            const double w = nbundle::dsp::kTwoPi * fc / safeSr;
            const double g = std::clamp(w / (1.0 + w), 0.01, 0.99);
            sh.hfEraseState += g * (satDeEmph - sh.hfEraseState);

            const double eraseBlend = std::clamp(0.45 + 0.40 * effDrive * std::min(1.0, fluxMag + 0.35), 0.0, 0.88);
            const double tapeWet = sh.tapeHeadBump.process(eraseBlend * sh.hfEraseState + (1.0 - eraseBlend) * satDeEmph);
            y = sh.dcBlock.process(x * (1.0 - effDrive) + (tapeWet * sagGain) * effDrive);
            break;
        }
        case 1: // TAPE 30: CCIR/AES pre/de-emphasis + mastering magnetic hysteresis + gentle HF self-erasure + 72 Hz head bump
        {
            sh.updateTapeFilters(1, safeSr);
            const double pre = 1.0 + effDrive * 3.0;
            const double biasOff = effBias * 0.25 * effDrive;
            const double xEmph = sh.tapePreEmph.process(x);

            const double xClamped = std::clamp(x, -4.0, 4.0);
            sh.fluxState += sh.fluxCoeff * (xClamped - sh.fluxState);
            const double hystField = xEmph * pre + (0.15 * effDrive) * sh.hystState + (0.08 * effDrive * pre) * sh.fluxState;
            const double hystTarget = std::tanh(std::clamp(hystField, -12.0, 12.0));
            sh.hystState += sh.hystCoeff * (hystTarget - sh.hystState);

            const double coreIn = xEmph * pre + (0.14 * effDrive) * sh.hystState + (0.07 * effDrive * pre) * sh.fluxState;
            const double satRaw = sh.tanhShaper.process(coreIn, biasOff) / std::max(0.45, std::tanh(pre));
            const double satDeEmph = sh.tapeDeEmph.process(satRaw);

            const double fluxMag = std::min(1.5, std::abs(sh.fluxState));
            const double fc = std::clamp(20000.0 - effDrive * (2400.0 + 3600.0 * fluxMag), 5800.0, safeSr * 0.45);
            const double w = nbundle::dsp::kTwoPi * fc / safeSr;
            const double g = std::clamp(w / (1.0 + w), 0.01, 0.99);
            sh.hfEraseState += g * (satDeEmph - sh.hfEraseState);

            const double eraseBlend = std::clamp(0.25 + 0.40 * effDrive * std::min(1.0, fluxMag + 0.20), 0.0, 0.70);
            const double tapeWet = sh.tapeHeadBump.process(eraseBlend * sh.hfEraseState + (1.0 - eraseBlend) * satDeEmph);
            y = sh.dcBlock.process(x * (1.0 - effDrive) + (tapeWet * sagGain) * effDrive);
            break;
        }
        case 2: // TRIODE: smooth C-infinity asymmetric class-A tube warmth (no u=0 kink)
        {
            const double pre = 1.0 + effDrive * 5.2;
            const double asym = (0.28 + effBias * 0.45) * effDrive;
            const double u = x * pre;
            const double v = u + 0.11 * (std::sqrt(u * u + 0.25) - 0.5);
            const double sat = sh.tanhShaper.process(v, asym) / std::max(0.40, std::tanh(pre));
            y = sh.dcBlock.process(x * (1.0 - effDrive) + (sat * sagGain) * effDrive);
            break;
        }
        case 3: // PENTODE: aggressive pushed tube with strong odd harmonics
        {
            const double pre = 1.0 + effDrive * 8.5;
            const double biasOff = effBias * 0.35 * effDrive;
            const double sat = sh.tanhShaper.process(x * pre, biasOff) / std::max(0.50, std::tanh(pre));
            // Add subtle extra 3rd-order bite via soft clip cascade
            const double bite = sh.atanShaper.process(sat * (1.0 + 1.2 * effDrive), 0.0);
            y = sh.dcBlock.process(x * (1.0 - effDrive) + ((0.60 * sat + 0.40 * bite) * sagGain) * effDrive);
            break;
        }
        case 4: // XFMR: iron-core transformer with magnetic hysteresis + LF core flux + eddy-current HF self-erasure
        {
            sh.updateTapeFilters(4, safeSr);
            const double xClamped = std::clamp(x, -4.0, 4.0);
            sh.fluxState += sh.fluxCoeff * (xClamped - sh.fluxState);
            const double pre = 1.0 + effDrive * 5.8;
            const double hystField = (x + 0.35 * effDrive * sh.fluxState) * pre + (0.28 * effDrive) * sh.hystState;
            const double hystTarget = std::tanh(std::clamp(hystField, -12.0, 12.0));
            sh.hystState += sh.hystCoeff * (hystTarget - sh.hystState);

            const double fluxDriven = (x + 0.35 * effDrive * sh.fluxState) * pre + (0.26 * effDrive) * sh.hystState;
            const double biasOff = effBias * 0.32 * effDrive;
            constexpr double invHalfPi = 2.0 / nbundle::dsp::kPi;
            const double norm = std::max(0.35, std::atan(pre) * invHalfPi);
            const double sat = sh.atanShaper.process(fluxDriven, biasOff) / norm;

            const double fluxMag = std::min(1.5, std::abs(sh.fluxState));
            const double fc = std::clamp(19500.0 - effDrive * (3000.0 + 5000.0 * fluxMag), 4000.0, safeSr * 0.45);
            const double w = nbundle::dsp::kTwoPi * fc / safeSr;
            const double g = std::clamp(w / (1.0 + w), 0.01, 0.99);
            sh.hfEraseState += g * (sat - sh.hfEraseState);

            const double eraseBlend = std::clamp(0.30 + 0.45 * effDrive * std::min(1.0, fluxMag + 0.20), 0.0, 0.80);
            const double xfmrWet = eraseBlend * sh.hfEraseState + (1.0 - eraseBlend) * sat;
            y = sh.dcBlock.process(x * (1.0 - effDrive) + (xfmrWet * sagGain) * effDrive);
            break;
        }
        case 5: // SOFT CLIP: ADAA1 atan soft clipper
        {
            const double pre = 1.0 + effDrive * 6.5;
            const double biasOff = effBias * 0.30 * effDrive;
            const double sat = sh.atanShaper.process(x * pre, biasOff);
            y = sh.dcBlock.process(x * (1.0 - effDrive) + (sat * sagGain) * effDrive);
            break;
        }
        case 6: // HARD CLIP: ADAA1 anti-aliased hard clipper
        default:
        {
            const double pre = 1.0 + effDrive * 7.5;
            const double biasOff = effBias * 0.25 * effDrive;
            const double sat = sh.hardClipShaper.process(x * pre, biasOff);
            y = sh.dcBlock.process(x * (1.0 - effDrive) + (sat * sagGain) * effDrive);
            break;
        }
    }
    return y;
}

void Processor::prepare(const juce::dsp::ProcessSpec& spec)
{
    baseSampleRate = std::max(8000.0, spec.sampleRate);
    maxBlockSize = std::max(64, static_cast<int>(spec.maximumBlockSize));

    os2x = std::make_unique<juce::dsp::Oversampling<float>>(
        2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, false);
    os4x = std::make_unique<juce::dsp::Oversampling<float>>(
        2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, false);

    os2x->initProcessing(static_cast<size_t>(maxBlockSize));
    os4x->initProcessing(static_cast<size_t>(maxBlockSize));

    for (auto& buf : wowBuffer)
        buf.assign(kWowBufSize, 0.0);
    for (auto& buf : dryDelayBuf)
        buf.assign(kDryDelaySize, 0.0f);

    dryAlignedBuffer.setSize(2, maxBlockSize);

    for (auto& kw : kWeightIn)  kw.prepare(baseSampleRate);
    for (auto& kw : kWeightWet) kw.prepare(baseSampleRate);

    activeOsIdx = -1;
    updateOversampledState(1);
    reset();
}

void Processor::updateOversampledState(int osIdx)
{
    osIdx = std::clamp(osIdx, 0, params::kOsCount - 1);
    if (osIdx == activeOsIdx)
        return;

    activeOsIdx = osIdx;
    const int factor = (osIdx == 2) ? 4 : (osIdx == 1 ? 2 : 1);
    activeOsSampleRate = baseSampleRate * static_cast<double>(factor);

    int lat = 0;
    if (osIdx == 1 && os2x)
        lat = static_cast<int>(std::lround(os2x->getLatencyInSamples()));
    else if (osIdx == 2 && os4x)
        lat = static_cast<int>(std::lround(os4x->getLatencyInSamples()));

    currentLatencySamples.store(std::clamp(lat, 0, kDryDelaySize - 4), std::memory_order_relaxed);

    for (int ch = 0; ch < 2; ++ch)
    {
        crossovers[static_cast<size_t>(ch)].reset();
        dryApLow[static_cast<size_t>(ch)].reset();
        dryApHigh[static_cast<size_t>(ch)].reset();
        for (int b = 0; b < 3; ++b)
            shapers[static_cast<size_t>(ch)][static_cast<size_t>(b)].prepare(activeOsSampleRate);
    }

    cachedLowXover = -1.0;
    cachedHighXover = -1.0;
}

void Processor::reset()
{
    if (os2x) os2x->reset();
    if (os4x) os4x->reset();

    for (int ch = 0; ch < 2; ++ch)
    {
        crossovers[static_cast<size_t>(ch)].reset();
        dryApLow[static_cast<size_t>(ch)].reset();
        dryApHigh[static_cast<size_t>(ch)].reset();
        preHpfFilter[static_cast<size_t>(ch)].reset();
        postLpfFilter[static_cast<size_t>(ch)].reset();
        for (int b = 0; b < 3; ++b)
            shapers[static_cast<size_t>(ch)][static_cast<size_t>(b)].reset();
        std::fill(wowBuffer[static_cast<size_t>(ch)].begin(), wowBuffer[static_cast<size_t>(ch)].end(), 0.0);
        std::fill(dryDelayBuf[static_cast<size_t>(ch)].begin(), dryDelayBuf[static_cast<size_t>(ch)].end(), 0.0f);
        toneLowShelf[static_cast<size_t>(ch)].reset();
        toneHighShelf[static_cast<size_t>(ch)].reset();
        kWeightIn[static_cast<size_t>(ch)].reset();
        kWeightWet[static_cast<size_t>(ch)].reset();
    }

    wowWritePos = 0;
    dryDelayWritePos = 0;
    preHpfActive = false;
    postLpfActive = false;
    cachedPreHpfHz = -1.0;
    cachedPostLpfHz = -1.0;
    smoothedSag = 0.0;
    smoothedEnvDrive = 0.0;
    autoInEnergy = 1.0e-6;
    autoWetEnergy = 1.0e-6;
    smoothedAutoGain = 1.0;

    atomInDbL.store(-60.0f, std::memory_order_relaxed);
    atomInDbR.store(-60.0f, std::memory_order_relaxed);
    atomOutDbL.store(-60.0f, std::memory_order_relaxed);
    atomOutDbR.store(-60.0f, std::memory_order_relaxed);
    atomSatActivityDb.store(0.0f, std::memory_order_relaxed);
    atomAutoGainDb.store(0.0f, std::memory_order_relaxed);
    for (int b = 0; b < 3; ++b)
    {
        atomBandInDb[static_cast<size_t>(b)].store(-60.0f, std::memory_order_relaxed);
        atomBandSatNorm[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
    }
    atomLiveInPeak.store(0.0f, std::memory_order_relaxed);
    atomLiveOutPeak.store(0.0f, std::memory_order_relaxed);
}

void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& state)
{
    using namespace nbundle::dsp;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = std::min(2, buffer.getNumChannels());
    if (numSamples <= 0 || numChannels <= 0)
        return;

    if (dryAlignedBuffer.getNumSamples() < numSamples)
        dryAlignedBuffer.setSize(2, numSamples, false, false, true);

    const bool powerOn   = loadBool(state, params::power, true);
    const int modelIdx   = std::clamp(loadInt(state, params::model, 0), 0, params::kModelCount - 1);
    const bool mbOn      = loadBool(state, params::multiband, true);
    const double lowXo   = static_cast<double>(loadFloat(state, params::lowXover, 220.0f));
    const double highXo  = static_cast<double>(loadFloat(state, params::highXover, 3200.0f));

    const std::array<double, 3> targetDrive {
        static_cast<double>(loadFloat(state, params::lowDrive, 32.0f)) * 0.01,
        static_cast<double>(loadFloat(state, params::midDrive, 38.0f)) * 0.01,
        static_cast<double>(loadFloat(state, params::highDrive, 25.0f)) * 0.01
    };
    const std::array<double, 3> targetBandGain {
        dbToLin(static_cast<double>(loadFloat(state, params::lowLevel, 0.0f))),
        dbToLin(static_cast<double>(loadFloat(state, params::midLevel, 0.0f))),
        dbToLin(static_cast<double>(loadFloat(state, params::highLevel, 0.0f)))
    };
    const std::array<bool, 3> bandSolo {
        loadBool(state, params::lowSolo, false),
        loadBool(state, params::midSolo, false),
        loadBool(state, params::highSolo, false)
    };
    const std::array<bool, 3> bandBypass {
        loadBool(state, params::lowBypass, false),
        loadBool(state, params::midBypass, false),
        loadBool(state, params::highBypass, false)
    };
    const std::array<int, 3> bandModelIdx {
        resolveBandModel(loadInt(state, params::lowModel, 0), modelIdx),
        resolveBandModel(loadInt(state, params::midModel, 0), modelIdx),
        resolveBandModel(loadInt(state, params::highModel, 0), modelIdx)
    };
    const bool anySolo = mbOn && (bandSolo[0] || bandSolo[1] || bandSolo[2]);

    const double targetBias     = static_cast<double>(loadFloat(state, params::bias, 12.0f)) * 0.01;
    const double targetSag      = static_cast<double>(loadFloat(state, params::sag, 0.0f)) * 0.01;
    const double targetEnvDrive = static_cast<double>(loadFloat(state, params::envDrive, 0.0f)) * 0.01;
    const double wowPct     = static_cast<double>(loadFloat(state, params::wowFlutter, 8.0f)) * 0.01;
    const double toneDb     = static_cast<double>(loadFloat(state, params::tone, 0.0f));
    const double targetMs   = static_cast<double>(loadFloat(state, params::msBalance, 0.0f)) * 0.01;
    const double preHpfHz   = static_cast<double>(loadFloat(state, params::preHpf, 20.0f));
    const double postLpfHz  = static_cast<double>(loadFloat(state, params::postLpf, 20000.0f));

    const int osIdx         = std::clamp(loadInt(state, params::oversampling, 1), 0, params::kOsCount - 1);
    const bool autoGainOn   = loadBool(state, params::autoGain, true);
    const bool deltaOn      = loadBool(state, params::delta, false);
    const double targetMix  = static_cast<double>(loadFloat(state, params::mix, 100.0f)) * 0.01;
    const double targetOut  = dbToLin(static_cast<double>(loadFloat(state, params::output, 0.0f)));

    updateOversampledState(osIdx);
    const int latSamples = currentLatencySamples.load(std::memory_order_relaxed);

    // Measure input peaks and push into latency-aligned dry delay
    float inPkL = 0.0f, inPkR = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const float sL = buffer.getSample(0, i);
        const float sR = (numChannels > 1) ? buffer.getSample(1, i) : sL;
        inPkL = std::max(inPkL, std::abs(sL));
        inPkR = std::max(inPkR, std::abs(sR));

        dryDelayBuf[0][static_cast<size_t>(dryDelayWritePos)] = sL;
        dryDelayBuf[1][static_cast<size_t>(dryDelayWritePos)] = sR;

        const int readPos = (dryDelayWritePos - latSamples + kDryDelaySize) & (kDryDelaySize - 1);
        dryAlignedBuffer.setSample(0, i, dryDelayBuf[0][static_cast<size_t>(readPos)]);
        dryAlignedBuffer.setSample(1, i, dryDelayBuf[1][static_cast<size_t>(readPos)]);

        dryDelayWritePos = (dryDelayWritePos + 1) & (kDryDelaySize - 1);
    }

    if (!powerOn)
    {
        // Latency-aligned transparent bypass
        for (int ch = 0; ch < numChannels; ++ch)
            buffer.copyFrom(ch, 0, dryAlignedBuffer, ch, 0, numSamples);

        const float dbL = static_cast<float>(linToDb(inPkL));
        const float dbR = static_cast<float>(linToDb(inPkR));
        atomInDbL.store(dbL, std::memory_order_relaxed);
        atomInDbR.store(dbR, std::memory_order_relaxed);
        atomOutDbL.store(dbL, std::memory_order_relaxed);
        atomOutDbR.store(dbR, std::memory_order_relaxed);
        atomSatActivityDb.store(0.0f, std::memory_order_relaxed);
        atomAutoGainDb.store(0.0f, std::memory_order_relaxed);
        atomLiveInPeak.store(std::max(inPkL, inPkR), std::memory_order_relaxed);
        atomLiveOutPeak.store(std::max(inPkL, inPkR), std::memory_order_relaxed);
        return;
    }

    // 0. Pre-saturation HPF Tone Guard (20 Hz = off, keeps sub-bass clean)
    const bool wantPreHpf = preHpfHz > 20.5;
    if (wantPreHpf)
    {
        if (!preHpfActive || std::abs(preHpfHz - cachedPreHpfHz) > 0.2)
        {
            if (!preHpfActive)
                for (int ch = 0; ch < 2; ++ch)
                    preHpfFilter[static_cast<size_t>(ch)].reset();
            cachedPreHpfHz = preHpfHz;
            for (int ch = 0; ch < 2; ++ch)
                preHpfFilter[static_cast<size_t>(ch)].setHighpass(baseSampleRate, preHpfHz, 0.70710678);
        }
        for (int i = 0; i < numSamples; ++i)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const double x = static_cast<double>(buffer.getSample(ch, i));
                buffer.setSample(ch, i, static_cast<float>(preHpfFilter[static_cast<size_t>(ch)].process(x)));
            }
        }
    }
    else if (preHpfActive)
    {
        for (int ch = 0; ch < 2; ++ch)
            preHpfFilter[static_cast<size_t>(ch)].reset();
    }
    preHpfActive = wantPreHpf;

    // 1. Pre-saturation Tape Wow & Flutter (base sample rate)
    const double wowIncL = kTwoPi * 0.54 / baseSampleRate;
    const double wowIncR = kTwoPi * 0.59 / baseSampleRate;
    const double fltIncL = kTwoPi * 6.40 / baseSampleRate;
    const double fltIncR = kTwoPi * 6.85 / baseSampleRate;
    const double smoothAlpha = 1.0 - std::exp(-1.0 / (0.015 * baseSampleRate));

    for (int i = 0; i < numSamples; ++i)
    {
        smoothedWowDepth += smoothAlpha * (wowPct - smoothedWowDepth);
        const bool applyWow = smoothedWowDepth > 1.0e-4;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const double x = static_cast<double>(buffer.getSample(ch, i));
            wowBuffer[static_cast<size_t>(ch)][static_cast<size_t>(wowWritePos)] = x;

            if (applyWow)
            {
                const double wMod = 0.5 + 0.5 * std::sin(wowPhase[static_cast<size_t>(ch)]);
                const double fMod = 0.5 + 0.5 * std::sin(flutterPhase[static_cast<size_t>(ch)]);
                const double delayMs = smoothedWowDepth * (2.6 * wMod + 0.45 * fMod);
                const double delaySmp = std::clamp(delayMs * 0.001 * baseSampleRate, 0.0, static_cast<double>(kWowBufSize - 8));

                const double readF = static_cast<double>(wowWritePos) - delaySmp;
                const int idx1 = (static_cast<int>(std::floor(readF)) % kWowBufSize + kWowBufSize) % kWowBufSize;
                const double frac = readF - std::floor(readF);
                const int idx0 = (idx1 - 1 + kWowBufSize) % kWowBufSize;
                const int idx2 = (idx1 + 1) % kWowBufSize;
                const int idx3 = (idx1 + 2) % kWowBufSize;

                const auto& wb = wowBuffer[static_cast<size_t>(ch)];
                const double y = hermite4(wb[static_cast<size_t>(idx0)], wb[static_cast<size_t>(idx1)],
                                          wb[static_cast<size_t>(idx2)], wb[static_cast<size_t>(idx3)], frac);
                buffer.setSample(ch, i, static_cast<float>(y));
            }
        }

        wowPhase[0] += wowIncL; if (wowPhase[0] > kTwoPi) wowPhase[0] -= kTwoPi;
        wowPhase[1] += wowIncR; if (wowPhase[1] > kTwoPi) wowPhase[1] -= kTwoPi;
        flutterPhase[0] += fltIncL; if (flutterPhase[0] > kTwoPi) flutterPhase[0] -= kTwoPi;
        flutterPhase[1] += fltIncR; if (flutterPhase[1] > kTwoPi) flutterPhase[1] -= kTwoPi;

        wowWritePos = (wowWritePos + 1) & (kWowBufSize - 1);
    }

    // Update crossovers & allpass-matched LR4 dry phase reference if frequencies changed
    if (mbOn != cachedMbOn)
    {
        cachedMbOn = mbOn;
        for (int ch = 0; ch < 2; ++ch)
        {
            dryApLow[static_cast<size_t>(ch)].reset();
            dryApHigh[static_cast<size_t>(ch)].reset();
        }
    }

    if (std::abs(lowXo - cachedLowXover) > 0.1 || std::abs(highXo - cachedHighXover) > 0.1)
    {
        cachedLowXover = lowXo;
        cachedHighXover = highXo;
        const double f1 = std::clamp(lowXo, 40.0, std::min(1500.0, activeOsSampleRate * 0.35));
        const double f2 = std::clamp(highXo, f1 * 1.6, std::min(14000.0, activeOsSampleRate * 0.42));
        for (int ch = 0; ch < 2; ++ch)
        {
            crossovers[static_cast<size_t>(ch)].setCrossovers(activeOsSampleRate, lowXo, highXo);
            setAllpass2(dryApLow[static_cast<size_t>(ch)], baseSampleRate, f1);
            setAllpass2(dryApHigh[static_cast<size_t>(ch)], baseSampleRate, f2);
        }
    }

    // 2. Oversampled Multiband Saturation Core (with true pre-shaper M/S matrix when active)
    std::array<double, 3> bandInSq { 0.0, 0.0, 0.0 };
    std::array<double, 3> bandDiffSq { 0.0, 0.0, 0.0 };
    int osSampleCount = 0;
    const bool useMsMatrix = (numChannels > 1) && (std::abs(targetMs) > 1.0e-4 || std::abs(smoothedMsBal) > 1.0e-4);

    auto processOversampledBlock = [&](juce::dsp::AudioBlock<float>& block)
    {
        const int osSamples = static_cast<int>(block.getNumSamples());
        const int osChans = std::min(2, static_cast<int>(block.getNumChannels()));
        const double osSmooth = 1.0 - std::exp(-1.0 / (0.010 * activeOsSampleRate));
        osSampleCount = osSamples * osChans;

        for (int i = 0; i < osSamples; ++i)
        {
            smoothedBias     += osSmooth * (targetBias     - smoothedBias);
            smoothedSag      += osSmooth * (targetSag      - smoothedSag);
            smoothedEnvDrive += osSmooth * (targetEnvDrive - smoothedEnvDrive);
            for (int b = 0; b < 3; ++b)
            {
                smoothedDrive[static_cast<size_t>(b)]    += osSmooth * (targetDrive[static_cast<size_t>(b)] - smoothedDrive[static_cast<size_t>(b)]);
                smoothedBandGain[static_cast<size_t>(b)] += osSmooth * (targetBandGain[static_cast<size_t>(b)] - smoothedBandGain[static_cast<size_t>(b)]);
            }

            std::array<double, 2> chIn {
                static_cast<double>(block.getSample(0, i)),
                (osChans > 1) ? static_cast<double>(block.getSample(1, i)) : 0.0
            };

            if (useMsMatrix && osChans > 1)
            {
                const double l = chIn[0];
                const double r = chIn[1];
                chIn[0] = 0.5 * (l + r); // Mid
                chIn[1] = 0.5 * (l - r); // Side
            }

            std::array<double, 2> chOut { 0.0, 0.0 };

            for (int ch = 0; ch < osChans; ++ch)
            {
                const double x = chIn[static_cast<size_t>(ch)];
                double outSmp = 0.0;

                if (mbOn)
                {
                    double lo = 0.0, mid = 0.0, hi = 0.0;
                    crossovers[static_cast<size_t>(ch)].process(x, lo, mid, hi);
                    const std::array<double, 3> bands { lo, mid, hi };

                    for (int b = 0; b < 3; ++b)
                    {
                        const double bx = bands[static_cast<size_t>(b)];
                        bandInSq[static_cast<size_t>(b)] += bx * bx;

                        double by = bx;
                        if (!bandBypass[static_cast<size_t>(b)])
                        {
                            by = processShaper(shapers[static_cast<size_t>(ch)][static_cast<size_t>(b)],
                                               bandModelIdx[static_cast<size_t>(b)], bx,
                                               smoothedDrive[static_cast<size_t>(b)],
                                               smoothedBias, smoothedSag, smoothedEnvDrive, activeOsSampleRate);
                            const double diff = by - bx;
                            bandDiffSq[static_cast<size_t>(b)] += diff * diff;
                            by *= smoothedBandGain[static_cast<size_t>(b)];
                        }

                        if (!anySolo || bandSolo[static_cast<size_t>(b)])
                            outSmp += by;
                    }
                }
                else
                {
                    // Fullband mode uses Mid band Drive, Level, Model, and Bypass
                    bandInSq[1] += x * x;
                    double by = x;
                    if (!bandBypass[1])
                    {
                        by = processShaper(shapers[static_cast<size_t>(ch)][1],
                                           bandModelIdx[1], x,
                                           smoothedDrive[1],
                                           smoothedBias, smoothedSag, smoothedEnvDrive, activeOsSampleRate);
                        const double diff = by - x;
                        bandDiffSq[1] += diff * diff;
                        by *= smoothedBandGain[1];
                    }
                    outSmp = by;
                }

                chOut[static_cast<size_t>(ch)] = outSmp;
            }

            if (useMsMatrix && osChans > 1)
            {
                block.setSample(0, i, static_cast<float>(chOut[0] + chOut[1]));
                block.setSample(1, i, static_cast<float>(chOut[0] - chOut[1]));
            }
            else
            {
                block.setSample(0, i, static_cast<float>(chOut[0]));
                if (osChans > 1)
                    block.setSample(1, i, static_cast<float>(chOut[1]));
            }
        }
    };

    if (activeOsIdx == 1 && os2x)
    {
        juce::dsp::AudioBlock<float> baseBlock(buffer);
        auto upBlock = os2x->processSamplesUp(baseBlock);
        processOversampledBlock(upBlock);
        os2x->processSamplesDown(baseBlock);
    }
    else if (activeOsIdx == 2 && os4x)
    {
        juce::dsp::AudioBlock<float> baseBlock(buffer);
        auto upBlock = os4x->processSamplesUp(baseBlock);
        processOversampledBlock(upBlock);
        os4x->processSamplesDown(baseBlock);
    }
    else
    {
        juce::dsp::AudioBlock<float> baseBlock(buffer);
        processOversampledBlock(baseBlock);
    }

    // 3. Post-saturation Tilt Tone EQ & Post LPF Tone Guard (20 kHz = off)
    if (std::abs(toneDb - cachedToneDb) > 0.01)
    {
        cachedToneDb = toneDb;
        for (int ch = 0; ch < 2; ++ch)
        {
            toneLowShelf[static_cast<size_t>(ch)].setShelf(baseSampleRate, 380.0, 0.65, -toneDb * 0.75, false);
            toneHighShelf[static_cast<size_t>(ch)].setShelf(baseSampleRate, 2400.0, 0.65, toneDb * 0.75, true);
        }
    }

    const bool wantPostLpf = postLpfHz < 19950.0;
    if (wantPostLpf)
    {
        if (!postLpfActive || std::abs(postLpfHz - cachedPostLpfHz) > 5.0)
        {
            if (!postLpfActive)
                for (int ch = 0; ch < 2; ++ch)
                    postLpfFilter[static_cast<size_t>(ch)].reset();
            cachedPostLpfHz = postLpfHz;
            for (int ch = 0; ch < 2; ++ch)
                postLpfFilter[static_cast<size_t>(ch)].setLowpass(baseSampleRate, postLpfHz, 0.70710678);
        }
    }
    else if (postLpfActive)
    {
        for (int ch = 0; ch < 2; ++ch)
            postLpfFilter[static_cast<size_t>(ch)].reset();
    }
    postLpfActive = wantPostLpf;

    // 4. Tilt EQ + Post LPF + M/S Balance + 1:1 K-Weighted Auto-Gain + Delta / Mix + Output
    const double autoAlpha = 1.0 - std::exp(-1.0 / (0.160 * baseSampleRate));
    const double gainAlpha = 1.0 - std::exp(-1.0 / (0.045 * baseSampleRate));
    float outPkL = 0.0f, outPkR = 0.0f;
    double satDiffSum = 0.0;
    double inRefSum = 0.0;
    float liveInPk = 0.0f, liveOutPk = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        smoothedMix     += smoothAlpha * (targetMix - smoothedMix);
        smoothedOutGain += smoothAlpha * (targetOut - smoothedOutGain);
        smoothedMsBal   += smoothAlpha * (targetMs  - smoothedMsBal);

        const double dryRawL = static_cast<double>(dryAlignedBuffer.getSample(0, i));
        const double dryRawR = static_cast<double>(dryAlignedBuffer.getSample(1, i));

        // Phase-coherent LR4 allpass reference for Multiband dry mix & DELTA
        double dryL = dryRawL;
        double dryR = dryRawR;
        if (mbOn)
        {
            dryL = dryApHigh[0].process(dryApLow[0].process(dryRawL));
            dryR = dryApHigh[1].process(dryApLow[1].process(dryRawR));
        }

        double wetL = static_cast<double>(buffer.getSample(0, i));
        double wetR = (numChannels > 1) ? static_cast<double>(buffer.getSample(1, i)) : wetL;

        // Tilt Tone EQ + Post LPF Tone Guard on wet
        wetL = toneHighShelf[0].process(toneLowShelf[0].process(wetL));
        wetR = toneHighShelf[1].process(toneLowShelf[1].process(wetR));
        if (postLpfActive)
        {
            wetL = postLpfFilter[0].process(wetL);
            wetR = postLpfFilter[1].process(wetR);
        }

        // M/S Saturation Balance (-1 = Mid only, 0 = Stereo, +1 = Side focus)
        if (numChannels > 1 && std::abs(smoothedMsBal) > 1.0e-4)
        {
            const double dryM = 0.5 * (dryL + dryR);
            const double dryS = 0.5 * (dryL - dryR);
            const double wetM = 0.5 * (wetL + wetR);
            const double wetS = 0.5 * (wetL - wetR);

            const double midWet  = std::clamp(1.0 - std::max(0.0, smoothedMsBal), 0.0, 1.0);
            const double sideWet = std::clamp(1.0 + std::min(0.0, smoothedMsBal), 0.0, 1.0);

            const double outM = dryM + midWet  * (wetM - dryM);
            const double outS = dryS + sideWet * (wetS - dryS);

            wetL = outM + outS;
            wetR = outM - outS;
        }

        // K-Weighted 1:1 Auto-Gain measurement
        const double kInL  = kWeightIn[0].process(dryL);
        const double kInR  = kWeightIn[1].process(dryR);
        const double kWetL = kWeightWet[0].process(wetL);
        const double kWetR = kWeightWet[1].process(wetR);

        const double instInE  = 0.5 * (kInL * kInL + kInR * kInR);
        const double instWetE = 0.5 * (kWetL * kWetL + kWetR * kWetR);

        if (instInE > 1.0e-6) // above ~-60 dBFS
        {
            autoInEnergy  += autoAlpha * (instInE  - autoInEnergy);
            autoWetEnergy += autoAlpha * (instWetE - autoWetEnergy);
        }

        double targetAutoGain = 1.0;
        if (autoGainOn && autoWetEnergy > 1.0e-7 && autoInEnergy > 1.0e-7)
            targetAutoGain = std::clamp(std::sqrt(autoInEnergy / autoWetEnergy), 0.125, 8.0); // +/- 18 dB

        smoothedAutoGain += gainAlpha * (targetAutoGain - smoothedAutoGain);
        const double compWetL = wetL * smoothedAutoGain;
        const double compWetR = wetR * smoothedAutoGain;

        const double diffL = compWetL - dryL;
        const double diffR = compWetR - dryR;
        satDiffSum += 0.5 * (diffL * diffL + diffR * diffR);
        inRefSum   += 0.5 * (dryL * dryL + dryR * dryR);

        liveInPk  = std::max(liveInPk,  static_cast<float>(std::max(std::abs(dryL), std::abs(dryR))));
        liveOutPk = std::max(liveOutPk, static_cast<float>(std::max(std::abs(compWetL), std::abs(compWetR))));

        double finalL = 0.0, finalR = 0.0;
        if (deltaOn)
        {
            finalL = diffL;
            finalR = diffR;
        }
        else
        {
            finalL = (dryL * (1.0 - smoothedMix) + compWetL * smoothedMix) * smoothedOutGain;
            finalR = (dryR * (1.0 - smoothedMix) + compWetR * smoothedMix) * smoothedOutGain;
        }

        buffer.setSample(0, i, static_cast<float>(finalL));
        if (numChannels > 1)
            buffer.setSample(1, i, static_cast<float>(finalR));

        outPkL = std::max(outPkL, static_cast<float>(std::abs(finalL)));
        outPkR = std::max(outPkR, static_cast<float>(std::abs(finalR)));
    }

    // Update atomic meters
    atomInDbL.store(static_cast<float>(linToDb(inPkL)), std::memory_order_relaxed);
    atomInDbR.store(static_cast<float>(linToDb(inPkR)), std::memory_order_relaxed);
    atomOutDbL.store(static_cast<float>(linToDb(outPkL)), std::memory_order_relaxed);
    atomOutDbR.store(static_cast<float>(linToDb(outPkR)), std::memory_order_relaxed);

    const double harmRatio = (inRefSum > 1.0e-7) ? std::sqrt(satDiffSum / inRefSum) : 0.0;
    const float satActivity = static_cast<float>(std::clamp(harmRatio * 24.0, 0.0, 24.0));
    atomSatActivityDb.store(satActivity, std::memory_order_relaxed);
    atomAutoGainDb.store(static_cast<float>(linToDb(smoothedAutoGain)), std::memory_order_relaxed);
    atomLiveInPeak.store(std::clamp(liveInPk, 0.0f, 1.0f), std::memory_order_relaxed);
    atomLiveOutPeak.store(std::clamp(liveOutPk, 0.0f, 1.0f), std::memory_order_relaxed);

    const double invOs = 1.0 / static_cast<double>(std::max(1, osSampleCount));
    for (int b = 0; b < 3; ++b)
    {
        const double bRms = std::sqrt(bandInSq[static_cast<size_t>(b)] * invOs);
        const double dRms = std::sqrt(bandDiffSq[static_cast<size_t>(b)] * invOs);
        atomBandInDb[static_cast<size_t>(b)].store(static_cast<float>(linToDb(bRms)), std::memory_order_relaxed);
        const float norm = (bRms > 1.0e-4) ? static_cast<float>(std::clamp((dRms / bRms) * 2.2, 0.0, 1.0)) : 0.0f;
        atomBandSatNorm[static_cast<size_t>(b)].store(norm, std::memory_order_relaxed);
    }
}

MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.inDbL = atomInDbL.load(std::memory_order_relaxed);
    m.inDbR = atomInDbR.load(std::memory_order_relaxed);
    m.outDbL = atomOutDbL.load(std::memory_order_relaxed);
    m.outDbR = atomOutDbR.load(std::memory_order_relaxed);
    m.satActivityDb = atomSatActivityDb.load(std::memory_order_relaxed);
    m.autoGainDb = atomAutoGainDb.load(std::memory_order_relaxed);
    for (int b = 0; b < 3; ++b)
    {
        m.bandInDb[static_cast<size_t>(b)] = atomBandInDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
        m.bandSatNorm[static_cast<size_t>(b)] = atomBandSatNorm[static_cast<size_t>(b)].load(std::memory_order_relaxed);
    }
    m.liveInPeak = atomLiveInPeak.load(std::memory_order_relaxed);
    m.liveOutPeak = atomLiveOutPeak.load(std::memory_order_relaxed);
    return m;
}
} // namespace NSat

#include "NAmpProcessor.h"
#include <algorithm>
#include <cmath>

namespace NAmp
{
namespace
{
inline double fastPeakToDb(double peak) noexcept
{
    return 20.0 * std::log10(std::max(1.0e-6, peak));
}

inline double smoothStepCoeff(double timeSec, double sr) noexcept
{
    return 1.0 - std::exp(-1.0 / std::max(1.0, timeSec * std::max(8000.0, sr)));
}
} // namespace

//==============================================================================
// CachedParams
//==============================================================================
void Processor::CachedParams::ensureBound(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    if (boundApvts == &apvts)
        return;
    boundApvts = &apvts;

    power.bind(apvts, params::kPower, 1.0f);
    input.bind(apvts, params::kInput, 0.0f);
    output.bind(apvts, params::kOutput, 0.0f);
    oversampling.bind(apvts, params::kOversampling, 1.0f);
    cabOn.bind(apvts, params::kCabOn, 1.0f);

    gateThresh.bind(apvts, params::kGateThresh, -68.0f);
    odOn.bind(apvts, params::kOdOn, 0.0f);
    odDrive.bind(apvts, params::kOdDrive, 45.0f);
    odTone.bind(apvts, params::kOdTone, 55.0f);
    odLevel.bind(apvts, params::kOdLevel, 65.0f);

    ampModel.bind(apvts, params::kAmpModel, 0.0f);
    gain.bind(apvts, params::kGain, 4.5f);
    bass.bind(apvts, params::kBass, 5.0f);
    mid.bind(apvts, params::kMid, 5.0f);
    treble.bind(apvts, params::kTreble, 5.0f);
    presence.bind(apvts, params::kPresence, 5.0f);
    depth.bind(apvts, params::kDepth, 5.0f);
    master.bind(apvts, params::kMaster, 5.5f);
    bright.bind(apvts, params::kBright, 0.0f);

    cabA.bind(apvts, params::kCabA, 0.0f);
    cabB.bind(apvts, params::kCabB, 1.0f);
    cabBlend.bind(apvts, params::kCabBlend, 25.0f);
    cabAHpf.bind(apvts, params::kCabAHpf, 75.0f);
    cabALpf.bind(apvts, params::kCabALpf, 9500.0f);
    cabBHpf.bind(apvts, params::kCabBHpf, 80.0f);
    cabBLpf.bind(apvts, params::kCabBLpf, 8800.0f);
    cabAir.bind(apvts, params::kCabAir, 30.0f);
    cabBPhase.bind(apvts, params::kCabBPhase, 0.0f);
    roomMix.bind(apvts, params::kRoomMix, 18.0f);
}

//==============================================================================
// ChannelAmpState
//==============================================================================
void Processor::ChannelAmpState::prepare(double osSr) noexcept
{
    const double safeSr = std::max(8000.0, osSr);
    odDc.prepare(safeSr, 12.0);
    dc1.prepare(safeSr, 12.0);
    dc2.prepare(safeSr, 12.0);
    dc3.prepare(safeSr, 12.0);
    dc4.prepare(safeSr, 12.0);
    powerDc.prepare(safeSr, 15.0);

    odPreHpf.setCutoff(safeSr, 260.0);
    odClipHpf.setCutoff(safeSr, 720.0);
    odMidPeak.setPeak(safeSr, 850.0, 1.15, 4.2);
    odToneLpf.setCutoff(safeSr, 3400.0);

    reset();
}

void Processor::ChannelAmpState::reset() noexcept
{
    odPreHpf.reset(); odClipHpf.reset(); odMidPeak.reset(); odToneLpf.reset();
    odClipper.reset(); odDc.reset();

    preInputHpf.reset(); brightShelf.reset(); voicingFilter1.reset(); voicingFilter2.reset();
    triode1.reset(); interHpf1.reset(); interLpf1.reset(); dc1.reset();
    triode2.reset(); interHpf2.reset(); interLpf2.reset(); dc2.reset();
    triode3.reset(); interHpf3.reset(); interLpf3.reset(); dc3.reset();
    triode4.reset(); postPreLpf.reset(); dc4.reset();

    tsBass.reset(); tsMid.reset(); tsTreble.reset();
    powerTube.reset(); powerDc.reset();
    sagEnv = 0.0;
}

//==============================================================================
// StereoRoomEngine
//==============================================================================
void Processor::StereoRoomEngine::prepare(double sr) noexcept
{
    const double scale = std::max(8000.0, sr) / 48000.0;
    constexpr std::array<int, kNumLines> baseL { 349, 557, 853, 1103 };
    constexpr std::array<int, kNumLines> baseR { 419, 641, 937, 1277 };
    for (int i = 0; i < kNumLines; ++i)
    {
        lenL[static_cast<size_t>(i)] = std::clamp(static_cast<int>(std::round(baseL[static_cast<size_t>(i)] * scale)), 32, kMaxDelay - 2);
        lenR[static_cast<size_t>(i)] = std::clamp(static_cast<int>(std::round(baseR[static_cast<size_t>(i)] * scale)), 32, kMaxDelay - 2);
    }
    dampCoeff = static_cast<float>(std::clamp(1.0 - std::exp(-nbundle::dsp::kTwoPi * 4200.0 / std::max(8000.0, sr)), 0.08, 0.85));
    feedback = 0.44f;
    roomHpfL.setHighpass(sr, 135.0, 0.7071);
    roomHpfR.setHighpass(sr, 135.0, 0.7071);
    reset();
}

void Processor::StereoRoomEngine::reset() noexcept
{
    for (int i = 0; i < kNumLines; ++i)
    {
        bufL[static_cast<size_t>(i)].fill(0.0f);
        bufR[static_cast<size_t>(i)].fill(0.0f);
    }
    idxL.fill(0);
    idxR.fill(0);
    dampL.fill(0.0f);
    dampR.fill(0.0f);
    roomHpfL.reset();
    roomHpfR.reset();
}

void Processor::StereoRoomEngine::processSample(float inL, float inR, float& outL, float& outR) noexcept
{
    const float xL = static_cast<float>(roomHpfL.process(static_cast<double>(inL)));
    const float xR = static_cast<float>(roomHpfR.process(static_cast<double>(inR)));

    std::array<float, kNumLines> yL {};
    std::array<float, kNumLines> yR {};

    for (int i = 0; i < kNumLines; ++i)
    {
        const size_t si = static_cast<size_t>(i);
        const float rawL = bufL[si][static_cast<size_t>(idxL[si])];
        const float rawR = bufR[si][static_cast<size_t>(idxR[si])];
        dampL[si] += dampCoeff * (rawL - dampL[si]);
        dampR[si] += dampCoeff * (rawR - dampR[si]);
        yL[si] = dampL[si];
        yR[si] = dampR[si];
    }

    // 4x4 orthogonal Hadamard mixing matrix (norm = 0.5)
    auto hadamardWrite = [&](const std::array<float, kNumLines>& y, float inj,
                             std::array<std::array<float, kMaxDelay>, kNumLines>& bufs,
                             std::array<int, kNumLines>& idxs,
                             const std::array<int, kNumLines>& lens,
                             float signFlip)
    {
        const float a = (y[0] + y[1] + y[2] + y[3]) * 0.5f;
        const float b = (y[0] - y[1] + y[2] - y[3]) * 0.5f;
        const float c = (y[0] + y[1] - y[2] - y[3]) * 0.5f;
        const float d = (y[0] - y[1] - y[2] + y[3]) * 0.5f;
        const std::array<float, kNumLines> fb { a, b, c, d };
        const std::array<float, kNumLines> inSigns { 1.0f, -1.0f * signFlip, 1.0f, -1.0f * signFlip };

        for (int i = 0; i < kNumLines; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            bufs[si][static_cast<size_t>(idxs[si])] = inj * inSigns[si] * 0.35f + fb[si] * feedback;
            if (++idxs[si] >= lens[si])
                idxs[si] = 0;
        }
    };

    hadamardWrite(yL, xL * 0.85f + xR * 0.15f, bufL, idxL, lenL,  1.0f);
    hadamardWrite(yR, xR * 0.85f + xL * 0.15f, bufR, idxR, lenR, -1.0f);

    outL = (yL[0] + yL[1] * 0.8f - yL[2] * 0.65f + yL[3] * 0.7f) * 0.52f;
    outR = (yR[0] - yR[1] * 0.8f + yR[2] * 0.65f + yR[3] * 0.7f) * 0.52f;
}

//==============================================================================
// Processor Construction & Preparation
//==============================================================================
Processor::Processor()
{
    formatManager.registerBasicFormats();
    smoothedSpecDb.fill(-72.0f);
    buildAllBuiltInCabs(48000.0);
}

void Processor::bindParameters(juce::AudioProcessorValueTreeState& apvts) noexcept
{
    cached.ensureBound(apvts);
}

float Processor::curveIndexToFreq(int idx) noexcept
{
    const float norm = static_cast<float>(std::clamp(idx, 0, kCurvePoints - 1)) / static_cast<float>(kCurvePoints - 1);
    return 20.0f * std::pow(1000.0f, norm); // 20 Hz .. 20 kHz log grid
}

//==============================================================================
// Procedural Minimum-Phase Acoustic Cabinet IR Synthesis (6 Flagship Cabinets)
//==============================================================================
double Processor::evalBuiltInCabAcousticMag(int cabIdx, double freqHz) noexcept
{
    const double f = std::max(15.0, freqHz);

    auto hpSlope = [f](double fc, double order) -> double
    {
        const double r = f / fc;
        return 1.0 / std::sqrt(1.0 + std::pow(1.0 / std::max(1.0e-4, r), 2.0 * order));
    };
    auto lpSlope = [f](double fc, double order) -> double
    {
        const double r = f / fc;
        return 1.0 / std::sqrt(1.0 + std::pow(r, 2.0 * order));
    };
    auto bellDb = [f](double fc, double q, double gainDb) -> double
    {
        const double x = std::log2(f / fc) * q;
        return gainDb / (1.0 + x * x * 4.0);
    };

    double mag = 1.0;
    double db = 0.0;

    switch (std::clamp(cabIdx, 0, params::kCabCount - 1))
    {
        case 0: // 4x12 V30 (SM57 + R121) - tight metal/rock mid-forward bite
            mag *= hpSlope(86.0, 2.5);
            mag *= lpSlope(4950.0, 3.6);
            db += bellDb(108.0, 2.0,  4.8);  // Closed-back 4x12 cab thump
            db += bellDb(260.0, 1.4, -2.6);  // Tight low-mid scoop
            db += bellDb(760.0, 1.8, -3.2);  // Classic V30 mid dip
            db += bellDb(2350.0, 2.2, 5.6);  // Iconic V30 upper-mid spike
            db += bellDb(3950.0, 2.6, 3.8);  // SM57 presence edge
            db += bellDb(6400.0, 2.0, -7.5); // Speaker cone fizz notch
            db += 1.4 * std::sin(nbundle::dsp::kTwoPi * f / 1750.0) * std::exp(-f / 6500.0);
            break;

        case 1: // 4x12 Greenback (57) - woody classic British rock crunch
            mag *= hpSlope(92.0, 2.3);
            mag *= lpSlope(4450.0, 3.4);
            db += bellDb(122.0, 1.8,  4.2);  // Warm resonant wood thump
            db += bellDb(480.0, 1.5,  2.8);  // Woody midrange body
            db += bellDb(1320.0, 1.9, 3.4);  // Classic Greenback bark
            db += bellDb(2950.0, 2.4, 2.4);  // Smooth bite
            db += bellDb(4100.0, 2.5, -4.2); // Softened fizz
            db += 1.2 * std::cos(nbundle::dsp::kTwoPi * f / 1420.0) * std::exp(-f / 5500.0);
            break;

        case 2: // 2x12 Open Twin - sparkling American open-back chime
            mag *= hpSlope(78.0, 2.0);
            mag *= lpSlope(6350.0, 2.8);
            db += bellDb(98.0,  1.6,  2.6);
            db += bellDb(420.0, 1.4, -3.5);  // Open-back dipole cancellation
            db += bellDb(1650.0, 1.6, 1.8);
            db += bellDb(3850.0, 1.9, 4.8);  // Sparkling Fender Jensen chime
            db += bellDb(5600.0, 2.2, 2.2);  // Extended clean top air
            db += 1.0 * std::sin(nbundle::dsp::kTwoPi * f / 2150.0) * std::exp(-f / 8000.0);
            break;

        case 3: // 1x12 Boutique Alnico - focused Alnico Blue chime + box bloom
            mag *= hpSlope(108.0, 2.4);
            mag *= lpSlope(5200.0, 3.1);
            db += bellDb(148.0, 2.1,  3.8);  // 1x12 cabinet box resonance
            db += bellDb(620.0, 1.6,  1.6);
            db += bellDb(2050.0, 2.3, 5.2);  // Alnico Blue signature chime
            db += bellDb(3300.0, 2.4, 2.6);
            db += bellDb(5400.0, 2.0, -4.5);
            db += 1.3 * std::sin(nbundle::dsp::kTwoPi * f / 1280.0) * std::exp(-f / 6000.0);
            break;

        case 4: // 8x10 Bass Fridge - Ampeg SVT sealed punch + growl
            mag *= hpSlope(46.0, 2.2);
            mag *= lpSlope(4200.0, 2.8);
            db += bellDb(68.0,  1.5,  4.6);  // Massive punchy SVT low end
            db += bellDb(145.0, 1.6,  3.2);  // Chest-hitting 8x10 punch
            db += bellDb(380.0, 1.4, -2.4);  // Clean out boxiness
            db += bellDb(920.0, 1.8,  3.4);  // Rock bass growl
            db += bellDb(2450.0, 2.0, 2.6);  // String/pick attack clank
            db += 0.9 * std::sin(nbundle::dsp::kTwoPi * f / 980.0) * std::exp(-f / 4500.0);
            break;

        case 5: // 1x15 Vintage Bass - deep warm sub-heavy 15" vintage tone
        default:
            mag *= hpSlope(38.0, 2.0);
            mag *= lpSlope(2850.0, 3.2);
            db += bellDb(58.0,  1.4,  6.0);  // Deep vintage 15" sub bloom
            db += bellDb(180.0, 1.5,  2.8);  // Warm wooly body
            db += bellDb(650.0, 1.5, -1.8);
            db += bellDb(1450.0, 1.8, 1.2);  // Gentle finger definition
            db += 0.8 * std::cos(nbundle::dsp::kTwoPi * f / 840.0) * std::exp(-f / 3500.0);
            break;
    }

    mag *= std::pow(10.0, db * 0.05);
    return std::clamp(mag, 1.0e-4, 24.0);
}

void Processor::computeIrCurveResponse(CabIrData& data, double sr)
{
    const double safeSr = std::max(8000.0, sr);
    const int n = std::clamp(data.length, 1, kMaxIrTaps);

    // Exact DTFT at the 128 logarithmic plot frequencies (runs only when IR changes, off audio thread)
    for (int i = 0; i < kCurvePoints; ++i)
    {
        const double freq = static_cast<double>(curveIndexToFreq(i));
        const double w = nbundle::dsp::kTwoPi * freq / safeSr;
        double re = 0.0;
        double im = 0.0;
        // Phase-shifted relative to peak tap so blend curves represent true acoustic phase
        for (int k = 0; k < n; ++k)
        {
            const double angle = -w * static_cast<double>(k);
            const double h = static_cast<double>(data.taps[static_cast<size_t>(k)]);
            re += h * std::cos(angle);
            im += h * std::sin(angle);
        }
        data.curveResponse[static_cast<size_t>(i)] = { static_cast<float>(re), static_cast<float>(im) };
    }
}

Processor::CabIrData Processor::synthesizeBuiltInCab(int cabIdx, double sr) const
{
    constexpr int kFftOrder = 10;
    constexpr int kN = 1 << kFftOrder; // 1024
    const double safeSr = std::max(8000.0, sr);

    juce::dsp::FFT fft(kFftOrder);
    std::vector<std::complex<float>> spec(kN);
    std::vector<std::complex<float>> cep(kN);

    // Step 1: Log-magnitude spectrum on symmetric N-point grid
    for (int k = 0; k <= kN / 2; ++k)
    {
        const double freq = static_cast<double>(k) * safeSr / static_cast<double>(kN);
        const double mag = evalBuiltInCabAcousticMag(cabIdx, freq);
        const float logMag = static_cast<float>(std::log(std::max(1.0e-4, mag)));
        spec[static_cast<size_t>(k)] = { logMag, 0.0f };
        if (k > 0 && k < kN / 2)
            spec[static_cast<size_t>(kN - k)] = { logMag, 0.0f };
    }

    // Step 2: Real cepstrum via inverse complex FFT
    fft.perform(spec.data(), cep.data(), true);

    // Step 3: Causal minimum-phase cepstral window
    for (int n = 1; n < kN / 2; ++n)
        cep[static_cast<size_t>(n)] *= 2.0f;
    for (int n = kN / 2 + 1; n < kN; ++n)
        cep[static_cast<size_t>(n)] = { 0.0f, 0.0f };

    // Step 4: Forward FFT -> complex exponentiation -> Inverse FFT = exact Minimum-Phase IR
    fft.perform(cep.data(), spec.data(), false);
    for (int k = 0; k < kN; ++k)
    {
        const float re = std::clamp(spec[static_cast<size_t>(k)].real(), -12.0f, 6.0f);
        const float im = spec[static_cast<size_t>(k)].imag();
        const float amp = std::exp(re);
        spec[static_cast<size_t>(k)] = { amp * std::cos(im), amp * std::sin(im) };
    }
    fft.perform(spec.data(), cep.data(), true);

    CabIrData out;
    out.length = kBuiltInTaps;
    out.name = params::kCabNames[static_cast<size_t>(std::clamp(cabIdx, 0, params::kCabCount - 1))];

    for (int i = 0; i < kBuiltInTaps; ++i)
    {
        float v = cep[static_cast<size_t>(i)].real();
        // Smooth cosine taper over final 48 taps
        if (i >= kBuiltInTaps - 48)
        {
            const float t = static_cast<float>(i - (kBuiltInTaps - 48)) / 48.0f;
            v *= 0.5f * (1.0f + std::cos(juce::MathConstants<float>::pi * t));
        }
        out.taps[static_cast<size_t>(i)] = v;
    }

    // Subtle acoustic cabinet enclosure early reflection (adds 3D wood realism)
    const int reflTap = std::clamp(static_cast<int>(safeSr * (0.0018 + 0.00035 * cabIdx)), 24, kBuiltInTaps - 8);
    out.taps[static_cast<size_t>(reflTap)]     -= 0.045f * out.taps[0];
    out.taps[static_cast<size_t>(reflTap + 1)] -= 0.030f * out.taps[0];

    // Remove residual DC offset
    double mean = 0.0;
    for (int i = 0; i < kBuiltInTaps; ++i)
        mean += static_cast<double>(out.taps[static_cast<size_t>(i)]);
    mean /= static_cast<double>(kBuiltInTaps);
    for (int i = 0; i < kBuiltInTaps; ++i)
        out.taps[static_cast<size_t>(i)] -= static_cast<float>(mean);

    // Calibrated broadband L2 normalization so all 6 cabs switch at consistent loudness
    double energy = 0.0;
    for (int i = 0; i < kBuiltInTaps; ++i)
    {
        const double v = static_cast<double>(out.taps[static_cast<size_t>(i)]);
        energy += v * v;
    }
    const float norm = (energy > 1.0e-12) ? static_cast<float>(0.85 / std::sqrt(energy)) : 1.0f;
    for (int i = 0; i < kBuiltInTaps; ++i)
        out.taps[static_cast<size_t>(i)] *= norm;

    computeIrCurveResponse(out, safeSr);
    return out;
}

void Processor::buildAllBuiltInCabs(double sr)
{
    for (int i = 0; i < params::kCabCount; ++i)
        builtInCabs[static_cast<size_t>(i)] = synthesizeBuiltInCab(i, sr);
}

//==============================================================================
// Custom WAV IR Loading
//==============================================================================
bool Processor::loadCustomIrFromFile(const juce::File& file, juce::String& errorOut, bool slotB)
{
    if (!file.existsAsFile())
    {
        errorOut = "IR file does not exist.";
        return false;
    }

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (!reader)
    {
        errorOut = "Unsupported audio format (use WAV/AIFF/FLAC).";
        return false;
    }

    const int64_t maxRead = std::min<int64_t>(reader->lengthInSamples, 96000);
    if (maxRead <= 0)
    {
        errorOut = "IR file is empty.";
        return false;
    }

    juce::AudioBuffer<float> tmp(static_cast<int>(std::max<unsigned int>(1u, reader->numChannels)),
                                 static_cast<int>(maxRead));
    reader->read(&tmp, 0, static_cast<int>(maxRead), 0, true, true);

    return loadCustomIrBuffer(tmp, reader->sampleRate, file.getFileNameWithoutExtension(), file.getFullPathName(), slotB);
}

bool Processor::loadCustomIrBuffer(const juce::AudioBuffer<float>& irBuffer, double irSampleRate,
                                   const juce::String& displayName, const juce::String& sourcePath, bool slotB)
{
    if (irBuffer.getNumChannels() <= 0 || irBuffer.getNumSamples() <= 0)
        return false;

    const double srcSr = std::max(8000.0, irSampleRate);
    const double dstSr = std::max(8000.0, baseSampleRate);
    const int srcLen = irBuffer.getNumSamples();
    const int numCh = irBuffer.getNumChannels();

    // Mono sum if stereo IR
    std::vector<float> monoSrc(static_cast<size_t>(srcLen), 0.0f);
    for (int i = 0; i < srcLen; ++i)
    {
        double sum = 0.0;
        for (int ch = 0; ch < numCh; ++ch)
            sum += static_cast<double>(irBuffer.getSample(ch, i));
        monoSrc[static_cast<size_t>(i)] = static_cast<float>(sum / static_cast<double>(numCh));
    }

    // Resample to baseSampleRate (4-point cubic interpolation)
    const double ratio = srcSr / dstSr;
    const int resampledLen = std::clamp(static_cast<int>(std::ceil(static_cast<double>(srcLen) / ratio)), 1, kMaxIrTaps);

    auto data = std::make_shared<CabIrData>();
    data->length = resampledLen;
    data->name = displayName.isNotEmpty() ? displayName : "Custom IR";
    data->path = sourcePath;

    for (int i = 0; i < resampledLen; ++i)
    {
        const double pos = static_cast<double>(i) * ratio;
        const int idx = static_cast<int>(std::floor(pos));
        const double frac = pos - static_cast<double>(idx);

        auto samp = [&](int k) -> double
        {
            if (k < 0 || k >= srcLen)
                return 0.0;
            return static_cast<double>(monoSrc[static_cast<size_t>(k)]);
        };
        const double y0 = samp(idx - 1);
        const double y1 = samp(idx);
        const double y2 = samp(idx + 1);
        const double y3 = samp(idx + 2);
        const double c0 = y1;
        const double c1 = 0.5 * (y2 - y0);
        const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
        const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        double v = ((c3 * frac + c2) * frac + c1) * frac + c0;

        if (resampledLen >= 64 && i >= resampledLen - 48)
        {
            const double t = static_cast<double>(i - (resampledLen - 48)) / 48.0;
            v *= 0.5 * (1.0 + std::cos(nbundle::dsp::kPi * t));
        }
        data->taps[static_cast<size_t>(i)] = static_cast<float>(v);
    }

    // Normalize L2 energy to match built-in studio cab level
    double energy = 0.0;
    for (int i = 0; i < resampledLen; ++i)
    {
        const double v = static_cast<double>(data->taps[static_cast<size_t>(i)]);
        energy += v * v;
    }
    if (energy > 1.0e-12)
    {
        const float norm = static_cast<float>(0.85 / std::sqrt(energy));
        for (int i = 0; i < resampledLen; ++i)
            data->taps[static_cast<size_t>(i)] *= norm;
    }

    computeIrCurveResponse(*data, dstSr);

    {
        std::lock_guard<std::mutex> lock(customIrMutex);
        if (slotB)
        {
            customCabB = std::move(data);
            customCabBActive.store(true, std::memory_order_release);
            cabBGen.fetch_add(1, std::memory_order_release);
        }
        else
        {
            customCabA = std::move(data);
            customCabAActive.store(true, std::memory_order_release);
            cabAGen.fetch_add(1, std::memory_order_release);
        }
    }
    return true;
}

void Processor::clearCustomIr(bool slotB)
{
    std::lock_guard<std::mutex> lock(customIrMutex);
    if (slotB)
    {
        customCabB.reset();
        customCabBActive.store(false, std::memory_order_release);
        cabBGen.fetch_add(1, std::memory_order_release);
    }
    else
    {
        customCabA.reset();
        customCabAActive.store(false, std::memory_order_release);
        cabAGen.fetch_add(1, std::memory_order_release);
    }
}

juce::String Processor::getCustomIrPath(bool slotB) const
{
    std::lock_guard<std::mutex> lock(customIrMutex);
    const auto& ptr = slotB ? customCabB : customCabA;
    return ptr ? ptr->path : juce::String();
}

juce::String Processor::getCustomIrName(bool slotB) const
{
    std::lock_guard<std::mutex> lock(customIrMutex);
    const auto& ptr = slotB ? customCabB : customCabA;
    return ptr ? ptr->name : juce::String();
}

//==============================================================================
// Tone Stack Configuration (Shared between RT Audio & OLED Curve Plot)
//==============================================================================
void Processor::configureToneFilters(double osSr, double baseSr, int ampModel, float bass, float mid, float treble,
                                     float presence, float depth, bool bright,
                                     nbundle::dsp::TptSvf64& brightShelf,
                                     nbundle::dsp::TptSvf64& tsBass,
                                     nbundle::dsp::TptSvf64& tsMid,
                                     nbundle::dsp::TptSvf64& tsTreble,
                                     nbundle::dsp::TptSvf64& nfbPresence,
                                     nbundle::dsp::TptSvf64& nfbDepth) noexcept
{
    // Normalized -1..+1 around 5.0
    const double bNorm = std::clamp((static_cast<double>(bass)     - 5.0) * 0.2, -1.0, 1.0);
    const double mNorm = std::clamp((static_cast<double>(mid)      - 5.0) * 0.2, -1.0, 1.0);
    const double tNorm = std::clamp((static_cast<double>(treble)   - 5.0) * 0.2, -1.0, 1.0);
    const double pNorm = std::clamp((static_cast<double>(presence) - 5.0) * 0.2, -1.0, 1.0);
    const double dNorm = std::clamp((static_cast<double>(depth)    - 5.0) * 0.2, -1.0, 1.0);

    double bassFreq = 115.0, midFreq = 620.0, midQ = 0.90, trebleFreq = 2500.0;
    double presFreq = 3800.0, depthFreq = 92.0, midBaseScoop = 0.0;

    switch (std::clamp(ampModel, 0, params::kAmpModelCount - 1))
    {
        case 0: // Tweed Clean (American scooped mid)
            bassFreq = 110.0; midFreq = 520.0; midQ = 0.85; trebleFreq = 2400.0;
            presFreq = 4100.0; depthFreq = 88.0; midBaseScoop = -1.8;
            break;
        case 1: // Brit Crunch (Marshall FMV mid bark)
            bassFreq = 120.0; midFreq = 680.0; midQ = 0.95; trebleFreq = 2600.0;
            presFreq = 3600.0; depthFreq = 98.0; midBaseScoop = 1.2;
            break;
        case 2: // Modern High-Gain (5150/Rectifier)
            bassFreq = 115.0; midFreq = 620.0; midQ = 1.05; trebleFreq = 2850.0;
            presFreq = 4000.0; depthFreq = 92.0; midBaseScoop = -1.2;
            break;
        case 3: // Boutique Vox (Top-Boost chime)
            bassFreq = 125.0; midFreq = 820.0; midQ = 0.90; trebleFreq = 3000.0;
            presFreq = 4400.0; depthFreq = 100.0; midBaseScoop = 0.5;
            break;
        case 4: // Bass SVT (Ampeg Baxandall + deep sub)
        default:
            bassFreq = 72.0; midFreq = 480.0; midQ = 0.85; trebleFreq = 2100.0;
            presFreq = 3200.0; depthFreq = 58.0; midBaseScoop = -0.8;
            break;
    }

    brightShelf.setShelf(osSr, 2300.0, 0.7071, bright ? 4.8 : 0.0, true);
    tsBass.setShelf(osSr, bassFreq, 0.7071, bNorm * 9.5, false);
    tsMid.setPeak(osSr, midFreq, midQ, midBaseScoop + mNorm * 10.5);
    tsTreble.setShelf(osSr, trebleFreq, 0.7071, tNorm * 9.5, true);
    nfbPresence.setShelf(baseSr, presFreq, 0.75, pNorm * 8.0, true);
    nfbDepth.setPeak(baseSr, depthFreq, 1.15, dNorm * 8.0);
}

void Processor::configureToneBiquadsForPlot(double sr, int ampModel, float bass, float mid, float treble,
                                           float presence, float depth, bool bright,
                                           nbundle::dsp::Biquad64& brightShelf,
                                           nbundle::dsp::Biquad64& tsBass,
                                           nbundle::dsp::Biquad64& tsMid,
                                           nbundle::dsp::Biquad64& tsTreble,
                                           nbundle::dsp::Biquad64& nfbPresence,
                                           nbundle::dsp::Biquad64& nfbDepth) noexcept
{
    const double bNorm = std::clamp((static_cast<double>(bass)     - 5.0) * 0.2, -1.0, 1.0);
    const double mNorm = std::clamp((static_cast<double>(mid)      - 5.0) * 0.2, -1.0, 1.0);
    const double tNorm = std::clamp((static_cast<double>(treble)   - 5.0) * 0.2, -1.0, 1.0);
    const double pNorm = std::clamp((static_cast<double>(presence) - 5.0) * 0.2, -1.0, 1.0);
    const double dNorm = std::clamp((static_cast<double>(depth)    - 5.0) * 0.2, -1.0, 1.0);

    double bassFreq = 115.0, midFreq = 620.0, midQ = 0.90, trebleFreq = 2500.0;
    double presFreq = 3800.0, depthFreq = 92.0, midBaseScoop = 0.0;

    switch (std::clamp(ampModel, 0, params::kAmpModelCount - 1))
    {
        case 0: bassFreq = 110.0; midFreq = 520.0; midQ = 0.85; trebleFreq = 2400.0; presFreq = 4100.0; depthFreq = 88.0; midBaseScoop = -1.8; break;
        case 1: bassFreq = 120.0; midFreq = 680.0; midQ = 0.95; trebleFreq = 2600.0; presFreq = 3600.0; depthFreq = 98.0; midBaseScoop =  1.2; break;
        case 2: bassFreq = 115.0; midFreq = 620.0; midQ = 1.05; trebleFreq = 2850.0; presFreq = 4000.0; depthFreq = 92.0; midBaseScoop = -1.2; break;
        case 3: bassFreq = 125.0; midFreq = 820.0; midQ = 0.90; trebleFreq = 3000.0; presFreq = 4400.0; depthFreq = 100.0; midBaseScoop =  0.5; break;
        case 4:
        default: bassFreq = 72.0; midFreq = 480.0; midQ = 0.85; trebleFreq = 2100.0; presFreq = 3200.0; depthFreq = 58.0; midBaseScoop = -0.8; break;
    }

    brightShelf.setShelf(sr, 2300.0, 0.7071, bright ? 4.8 : 0.0, true);
    tsBass.setShelf(sr, bassFreq, 0.7071, bNorm * 9.5, false);
    tsMid.setPeak(sr, midFreq, midQ, midBaseScoop + mNorm * 10.5);
    tsTreble.setShelf(sr, trebleFreq, 0.7071, tNorm * 9.5, true);
    nfbPresence.setShelf(sr, presFreq, 0.75, pNorm * 8.0, true);
    nfbDepth.setPeak(sr, depthFreq, 1.15, dNorm * 8.0);
}

//==============================================================================
// Prepare & Reset
//==============================================================================
void Processor::prepare(double sampleRate, int maxBlockSize)
{
    baseSampleRate = std::max(8000.0, sampleRate);
    preparedBlockSize = std::max(64, maxBlockSize);

    // Use integer latency so Power Bypass has bit-exact PDC alignment
    os2x = std::make_unique<juce::dsp::Oversampling<float>>(
        2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, false, true);
    os4x = std::make_unique<juce::dsp::Oversampling<float>>(
        2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, false, true);

    os2x->initProcessing(static_cast<size_t>(preparedBlockSize));
    os4x->initProcessing(static_cast<size_t>(preparedBlockSize));
    workBuffer.setSize(2, preparedBlockSize, false, true, true);
    dryDelaySize = std::max(2048, preparedBlockSize + 512);
    for (auto& buf : dryDelayBuf)
        buf.assign(static_cast<size_t>(dryDelaySize), 0.0f);

    gateEnvCoeff = smoothStepCoeff(0.0005, baseSampleRate);
    gateAttCoeff = smoothStepCoeff(0.0010, baseSampleRate); // 1 ms tight attack
    gateRelCoeff = smoothStepCoeff(0.0450, baseSampleRate); // 45 ms tight release
    gateHoldMax  = std::max(16, static_cast<int>(baseSampleRate * 0.015));

    buildAllBuiltInCabs(baseSampleRate);
    convA.prepare(baseSampleRate);
    convB.prepare(baseSampleRate);
    roomEngine.prepare(baseSampleRate);
    for (int c = 0; c < 2; ++c)
        postOsDcBlock[static_cast<size_t>(c)].prepare(baseSampleRate, 12.0);

    // Load default built-in cabs immediately (or active custom cabs)
    rtBuiltInCabA = -1;
    rtBuiltInCabB = -1;
    convA.loadTaps(builtInCabs[0].taps.data(), builtInCabs[0].length, true);
    convB.loadTaps(builtInCabs[1].taps.data(), builtInCabs[1].length, true);
    rtBuiltInCabA = 0;
    rtBuiltInCabB = 1;

    activeOsIdx = -1;
    updateOversamplingMode(1); // 4x HQ default
    reset();
}

void Processor::updateOversamplingMode(int osIdx)
{
    osIdx = std::clamp(osIdx, 0, params::kOsCount - 1);
    if (osIdx == activeOsIdx)
        return;

    activeOsIdx = osIdx;
    const int factor = (osIdx == 1) ? 4 : 2;
    activeOsSampleRate = baseSampleRate * static_cast<double>(factor);

    int lat = 0;
    if (osIdx == 0 && os2x)
    {
        os2x->reset();
        lat = static_cast<int>(std::lround(os2x->getLatencyInSamples()));
    }
    else if (osIdx == 1 && os4x)
    {
        os4x->reset();
        lat = static_cast<int>(std::lround(os4x->getLatencyInSamples()));
    }

    currentLatencySamples.store(std::clamp(lat, 0, dryDelaySize - preparedBlockSize - 4), std::memory_order_relaxed);
    sagAttCoeff = smoothStepCoeff(0.006, activeOsSampleRate);
    sagRelCoeff = smoothStepCoeff(0.095, activeOsSampleRate);

    for (auto& ch : ampCh)
        ch.prepare(activeOsSampleRate);
    lastConfiguredAmpModel = -1;
}

void Processor::reset()
{
    if (os2x) os2x->reset();
    if (os4x) os4x->reset();
    for (auto& buf : dryDelayBuf)
        std::fill(buf.begin(), buf.end(), 0.0f);
    dryDelayWritePos = 0;

    gateEnv = 0.0;
    gateGain = 1.0;
    gateHoldSamples = 0;
    gateIsOpen = true;

    for (auto& ch : ampCh)
        ch.reset();
    lastConfiguredAmpModel = -1;

    convA.reset();
    convB.reset();
    for (int c = 0; c < 2; ++c)
    {
        nfbPresenceBase[static_cast<size_t>(c)].reset();
        nfbDepthBase[static_cast<size_t>(c)].reset();
        postOsDcBlock[static_cast<size_t>(c)].reset();
        cabAHpfFilter[static_cast<size_t>(c)].reset();
        cabALpfFilter[static_cast<size_t>(c)].reset();
        cabBHpfFilter[static_cast<size_t>(c)].reset();
        cabBLpfFilter[static_cast<size_t>(c)].reset();
        cabAirLowShelf[static_cast<size_t>(c)].reset();
        cabAirHighShelf[static_cast<size_t>(c)].reset();
    }
    roomEngine.reset();
    specRing.fill(0.0f);
    smoothedSpecDb.fill(-72.0f);
    specWritePos.store(0, std::memory_order_relaxed);

    meterInDbL.store(-60.0f, std::memory_order_relaxed);
    meterInDbR.store(-60.0f, std::memory_order_relaxed);
    meterOutDbL.store(-60.0f, std::memory_order_relaxed);
    meterOutDbR.store(-60.0f, std::memory_order_relaxed);
    meterGrDb.store(0.0f, std::memory_order_relaxed);
    meterSagDb.store(0.0f, std::memory_order_relaxed);
    meterGateOpen.store(true, std::memory_order_relaxed);
}

//==============================================================================
// Main Real-Time Audio Processing
//==============================================================================
void Processor::process(juce::AudioBuffer<float>& buffer, juce::AudioProcessorValueTreeState& apvts)
{
    cached.ensureBound(apvts);

    const int numSamples = buffer.getNumSamples();
    const int numCh = std::min(buffer.getNumChannels(), 2);
    if (numSamples <= 0 || numCh <= 0)
        return;

    // 1. Read cached atomic parameters (zero string lookup)
    const bool  powerOn    = cached.power.loadBool();
    const double inputLin  = nbundle::dsp::dbToLin(static_cast<double>(cached.input.load()));
    const double outputLin = nbundle::dsp::dbToLin(static_cast<double>(cached.output.load()));
    const int   osIdx      = std::clamp(cached.oversampling.loadInt(), 0, params::kOsCount - 1);
    const bool  cabEnabled = cached.cabOn.loadBool();

    const double gateThreshDb = static_cast<double>(cached.gateThresh.load());
    const bool   odEnabled    = cached.odOn.loadBool();
    const double odDrive01    = std::clamp(static_cast<double>(cached.odDrive.load()) * 0.01, 0.0, 1.0);
    const double odTone01     = std::clamp(static_cast<double>(cached.odTone.load()) * 0.01, 0.0, 1.0);
    const double odLevel01    = std::clamp(static_cast<double>(cached.odLevel.load()) * 0.01, 0.0, 1.0);

    const int   ampModel  = std::clamp(cached.ampModel.loadInt(), 0, params::kAmpModelCount - 1);
    const float gainVal   = std::clamp(cached.gain.load(), 0.0f, 10.0f);
    const float bassVal   = std::clamp(cached.bass.load(), 0.0f, 10.0f);
    const float midVal    = std::clamp(cached.mid.load(), 0.0f, 10.0f);
    const float trebleVal = std::clamp(cached.treble.load(), 0.0f, 10.0f);
    const float presVal   = std::clamp(cached.presence.load(), 0.0f, 10.0f);
    const float depthVal  = std::clamp(cached.depth.load(), 0.0f, 10.0f);
    const float masterVal = std::clamp(cached.master.load(), 0.0f, 10.0f);
    const bool  brightOn  = cached.bright.loadBool();

    const int   cabAIdx   = std::clamp(cached.cabA.loadInt(), 0, params::kCabCount - 1);
    const int   cabBIdx   = std::clamp(cached.cabB.loadInt(), 0, params::kCabCount - 1);
    const double cabBlendTarget = std::clamp(static_cast<double>(cached.cabBlend.load()) * 0.01, 0.0, 1.0);
    const double cabAHpfHz = std::clamp(static_cast<double>(cached.cabAHpf.load()), 40.0, 300.0);
    const double cabALpfHz = std::clamp(static_cast<double>(cached.cabALpf.load()), 3000.0, 16000.0);
    const double cabBHpfHz = std::clamp(static_cast<double>(cached.cabBHpf.load()), 40.0, 300.0);
    const double cabBLpfHz = std::clamp(static_cast<double>(cached.cabBLpf.load()), 3000.0, 16000.0);
    const double cabAir01  = std::clamp(static_cast<double>(cached.cabAir.load()) * 0.01, 0.0, 1.0);
    const float  cabBPhaseSign = cached.cabBPhase.loadBool() ? -1.0f : 1.0f;
    const double roomMixTarget = std::clamp(static_cast<double>(cached.roomMix.load()) * 0.01, 0.0, 1.0);

    // Update oversampling mode if changed
    updateOversamplingMode(osIdx);
    const int latency = currentLatencySamples.load(std::memory_order_relaxed);

    // Measure input peaks & feed exact-PDC dry delay buffer
    double inPeakL = 0.0, inPeakR = 0.0;
    const int safeSamples = std::min(numSamples, workBuffer.getNumSamples());

    // Sync Cabinet IRs (lock-free fast path in steady state)
    const uint32_t curGenA = cabAGen.load(std::memory_order_acquire);
    const bool custA = customCabAActive.load(std::memory_order_acquire);
    if (curGenA != rtCabAGen || (!custA && rtBuiltInCabA != cabAIdx))
    {
        if (custA)
        {
            std::unique_lock<std::mutex> lock(customIrMutex, std::try_to_lock);
            if (lock.owns_lock() && customCabA)
            {
                convA.loadTaps(customCabA->taps.data(), customCabA->length, false);
                rtCabAGen = curGenA;
                rtBuiltInCabA = -1;
            }
        }
        else
        {
            convA.loadTaps(builtInCabs[static_cast<size_t>(cabAIdx)].taps.data(),
                           builtInCabs[static_cast<size_t>(cabAIdx)].length, false);
            rtCabAGen = curGenA;
            rtBuiltInCabA = cabAIdx;
        }
    }

    const uint32_t curGenB = cabBGen.load(std::memory_order_acquire);
    const bool custB = customCabBActive.load(std::memory_order_acquire);
    if (curGenB != rtCabBGen || (!custB && rtBuiltInCabB != cabBIdx))
    {
        if (custB)
        {
            std::unique_lock<std::mutex> lock(customIrMutex, std::try_to_lock);
            if (lock.owns_lock() && customCabB)
            {
                convB.loadTaps(customCabB->taps.data(), customCabB->length, false);
                rtCabBGen = curGenB;
                rtBuiltInCabB = -1;
            }
        }
        else
        {
            convB.loadTaps(builtInCabs[static_cast<size_t>(cabBIdx)].taps.data(),
                           builtInCabs[static_cast<size_t>(cabBIdx)].length, false);
            rtCabBGen = curGenB;
            rtBuiltInCabB = cabBIdx;
        }
    }

    // Store dry signal into PDC ring buffer and prepare workBuffer (Input Trim + Noise Gate)
    const double paramSmCoeff = smoothStepCoeff(0.008, baseSampleRate);
    double maxGateGrDb = 0.0;
    const bool gateActive = (gateThreshDb > -79.5);
    const double openThreshLin  = nbundle::dsp::dbToLin(gateThreshDb);
    const double closeThreshLin = nbundle::dsp::dbToLin(gateThreshDb - 4.0);
    constexpr double kGateFloor = 0.00025118864; // -72 dB closed floor

    for (int i = 0; i < safeSamples; ++i)
    {
        const float rawL = buffer.getSample(0, i);
        const float rawR = (numCh > 1) ? buffer.getSample(1, i) : rawL;

        inPeakL = std::max(inPeakL, static_cast<double>(std::abs(rawL)));
        inPeakR = std::max(inPeakR, static_cast<double>(std::abs(rawR)));

        dryDelayBuf[0][static_cast<size_t>(dryDelayWritePos)] = rawL;
        dryDelayBuf[1][static_cast<size_t>(dryDelayWritePos)] = rawR;
        if (++dryDelayWritePos >= dryDelaySize)
            dryDelayWritePos = 0;

        inputGainSm += paramSmCoeff * (inputLin - inputGainSm);
        const double xL = static_cast<double>(rawL) * inputGainSm;
        const double xR = static_cast<double>(rawR) * inputGainSm;

        // Precision Guitar Noise Gate (1 ms attack, 15 ms hold, 45 ms release, 4 dB hysteresis)
        double gLin = 1.0;
        if (gateActive)
        {
            const double det = std::max(std::abs(xL), std::abs(xR));
            if (det > gateEnv)
                gateEnv += gateEnvCoeff * (det - gateEnv);
            else
                gateEnv += (gateEnvCoeff * 0.25) * (det - gateEnv);

            if (gateEnv >= openThreshLin)
            {
                gateIsOpen = true;
                gateHoldSamples = gateHoldMax;
            }
            else if (gateIsOpen)
            {
                if (gateEnv < closeThreshLin)
                {
                    if (gateHoldSamples > 0)
                        --gateHoldSamples;
                    else
                        gateIsOpen = false;
                }
                else
                {
                    gateHoldSamples = gateHoldMax;
                }
            }

            const double targetGate = gateIsOpen ? 1.0 : kGateFloor;
            const double coeff = (targetGate > gateGain) ? gateAttCoeff : gateRelCoeff;
            gateGain += coeff * (targetGate - gateGain);
            gLin = gateGain;
            const double grDb = std::max(0.0, -20.0 * std::log10(std::max(1.0e-5, gLin)));
            if (grDb > maxGateGrDb)
                maxGateGrDb = grDb;
        }
        else
        {
            gateIsOpen = true;
            gateGain += gateAttCoeff * (1.0 - gateGain);
            gLin = gateGain;
        }

        workBuffer.setSample(0, i, static_cast<float>(xL * gLin));
        workBuffer.setSample(1, i, static_cast<float>(xR * gLin));
    }

    // Fast path: if fully bypassed (power == false and smooth reached 0), output exact PDC-aligned dry!
    if (!powerOn && powerMixSmooth <= 1.0e-4f)
    {
        powerMixSmooth = 0.0f;
        for (int i = 0; i < safeSamples; ++i)
        {
            int rdPos = dryDelayWritePos - safeSamples + i - latency;
            while (rdPos < 0) rdPos += dryDelaySize;
            rdPos %= dryDelaySize;
            const float dL = dryDelayBuf[0][static_cast<size_t>(rdPos)];
            const float dR = dryDelayBuf[1][static_cast<size_t>(rdPos)];
            buffer.setSample(0, i, dL);
            if (numCh > 1)
                buffer.setSample(1, i, dR);
        }
        meterInDbL.store(static_cast<float>(fastPeakToDb(inPeakL)), std::memory_order_relaxed);
        meterInDbR.store(static_cast<float>(fastPeakToDb(inPeakR)), std::memory_order_relaxed);
        meterOutDbL.store(static_cast<float>(fastPeakToDb(inPeakL)), std::memory_order_relaxed);
        meterOutDbR.store(static_cast<float>(fastPeakToDb(inPeakR)), std::memory_order_relaxed);
        meterGrDb.store(0.0f, std::memory_order_relaxed);
        meterSagDb.store(0.0f, std::memory_order_relaxed);
        meterGateOpen.store(true, std::memory_order_relaxed);
        return;
    }

    // Configure per-model preamp & tone filters at activeOsSampleRate
    const double osSr = activeOsSampleRate;
    const bool modelChanged = (ampModel != lastConfiguredAmpModel);
    if (modelChanged)
        lastConfiguredAmpModel = ampModel;

    const double odToneFreq = 1200.0 + odTone01 * 4400.0;
    const double odClipGain = 1.6 + odDrive01 * 14.5;
    const double odOutBoost = 0.55 + odLevel01 * 1.95;

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& st = ampCh[static_cast<size_t>(ch)];
        st.odToneLpf.setCutoff(osSr, odToneFreq);

        if (modelChanged)
        {
            switch (ampModel)
            {
                case 0: // Tweed Clean
                    st.preInputHpf.setCutoff(osSr, 50.0);
                    st.voicingFilter1.setPeak(osSr, 2600.0, 0.9, 1.5);
                    st.voicingFilter2.setUnity();
                    st.interHpf1.setCutoff(osSr, 55.0);
                    st.interLpf1.setCutoff(osSr, 8500.0);
                    st.postPreLpf.setCutoff(osSr, 10500.0);
                    break;
                case 1: // Brit Crunch (Plexi/JCM800)
                    st.preInputHpf.setCutoff(osSr, 90.0);
                    st.voicingFilter1.setPeak(osSr, 1450.0, 1.1, 3.2);
                    st.voicingFilter2.setPeak(osSr, 320.0, 1.0, -1.5);
                    st.interHpf1.setCutoff(osSr, 125.0);
                    st.interLpf1.setCutoff(osSr, 5800.0);
                    st.interHpf2.setCutoff(osSr, 110.0);
                    st.interLpf2.setCutoff(osSr, 5400.0);
                    st.postPreLpf.setCutoff(osSr, 7200.0);
                    break;
                case 2: // Modern High-Gain (5150 / Rectifier 4-stage cascade with authentic 1st-order RC coupling)
                    st.preInputHpf.setCutoff(osSr, 155.0);
                    st.voicingFilter1.setPeak(osSr, 1850.0, 1.15, 3.8);
                    st.voicingFilter2.setPeak(osSr, 420.0, 1.1, -2.5);
                    st.interHpf1.setCutoff(osSr, 195.0);
                    st.interLpf1.setCutoff(osSr, 5600.0);
                    st.interHpf2.setCutoff(osSr, 185.0);
                    st.interLpf2.setCutoff(osSr, 5000.0);
                    st.interHpf3.setCutoff(osSr, 145.0);
                    st.interLpf3.setCutoff(osSr, 5400.0);
                    st.postPreLpf.setCutoff(osSr, 6400.0);
                    break;
                case 3: // Boutique Vox (EL84 Top-Boost chime)
                    st.preInputHpf.setCutoff(osSr, 75.0);
                    st.voicingFilter1.setPeak(osSr, 3100.0, 1.0, 3.4);
                    st.voicingFilter2.setPeak(osSr, 950.0, 1.0, 1.2);
                    st.interHpf1.setCutoff(osSr, 95.0);
                    st.interLpf1.setCutoff(osSr, 7200.0);
                    st.postPreLpf.setCutoff(osSr, 8600.0);
                    break;
                case 4: // Bass SVT (full sub-bass 60 Hz preservation + Ultra Lo/Hi)
                default:
                    st.preInputHpf.setCutoff(osSr, 22.0);
                    st.voicingFilter1.setShelf(osSr, 95.0, 0.7071, 3.6, false);   // SVT Ultra-Lo punch
                    st.voicingFilter2.setPeak(osSr, 2600.0, 1.1, 2.2);            // SVT finger clank
                    st.interHpf1.setCutoff(osSr, 24.0);
                    st.interLpf1.setCutoff(osSr, 6800.0);
                    st.postPreLpf.setCutoff(osSr, 7800.0);
                    break;
            }
        }

        configureToneFilters(osSr, baseSampleRate, ampModel, bassVal, midVal, trebleVal, presVal, depthVal, brightOn,
                             st.brightShelf, st.tsBass, st.tsMid, st.tsTreble,
                             nfbPresenceBase[static_cast<size_t>(ch)], nfbDepthBase[static_cast<size_t>(ch)]);
    }

    // Preamp & Power Amp gain staging (calibrated headroom so hot presets peak cleanly around -3..0 dBFS)
    const double gainNorm = static_cast<double>(gainVal) * 0.1;   // 0..1
    const double masterNorm = static_cast<double>(masterVal) * 0.1; // 0..1
    const double powerDrive = 0.45 + masterNorm * masterNorm * 3.4;
    const double powerMakeup = 0.58 / (0.65 + masterNorm * 1.15);
    const double sagStrength = 0.15 + masterNorm * masterNorm * 1.35;

    // 2. Upsample -> Overdrive + 5-Model Tube Preamp + Tone Stack + Power Amp/Sag -> Downsample
    juce::dsp::AudioBlock<float> baseBlock(workBuffer.getArrayOfWritePointers(), 2, static_cast<size_t>(safeSamples));
    auto* activeOs = (osIdx == 1) ? os4x.get() : os2x.get();
    auto osBlock = activeOs->processSamplesUp(baseBlock);
    const size_t osNumSamples = osBlock.getNumSamples();

    double maxSagDb = 0.0;

    for (size_t ch = 0; ch < 2; ++ch)
    {
        float* __restrict data = osBlock.getChannelPointer(ch);
        auto& st = ampCh[ch];

        for (size_t i = 0; i < osNumSamples; ++i)
        {
            double x = static_cast<double>(data[i]);

            // Stage A: Optional Tube Screamer Overdrive Pedal
            if (odEnabled)
            {
                const double tightIn = st.odPreHpf.processHp(x);
                const double hp720   = st.odClipHpf.processHp(tightIn);
                const double clipped = st.odClipper.process(hp720 * odClipGain, 0.14);
                double odOut = tightIn * 0.22 + clipped * 0.78;
                odOut = st.odMidPeak.process(odOut);
                odOut = st.odToneLpf.processLp(odOut);
                x = st.odDc.process(odOut * odOutBoost);
            }

            // Stage B: Input Coupling HPF + Bright Cap + Voicing
            x = st.preInputHpf.processHp(x);
            if (brightOn)
                x = st.brightShelf.process(x);
            x = st.voicingFilter1.process(x);
            x = st.voicingFilter2.process(x);

            // Stage C: 5 Distinct Tube Preamp Topologies (4x/2x ADAA1 Triodes)
            switch (ampModel)
            {
                case 0: // TWEED CLEAN: Sparkling 2-stage 12AX7 with lush clean headroom
                {
                    const double g1 = 0.65 + gainNorm * 1.95;
                    const double g2 = 0.75 + gainNorm * 1.45;
                    double s1 = st.triode1.process(x * g1, 0.12) / std::max(0.85, g1 * 0.55);
                    s1 = st.dc1.process(st.interLpf1.processLp(st.interHpf1.processHp(s1)));
                    double s2 = st.triode2.process(s1 * g2, -0.09) * 0.80;
                    x = st.dc2.process(st.postPreLpf.processLp(s2));
                    break;
                }
                case 1: // BRIT CRUNCH: 3-stage Marshall Plexi/JCM800 + cathode-follower grind
                {
                    const double g1 = 1.6 + gainNorm * 5.2;
                    const double g2 = 1.5 + gainNorm * 4.2;
                    const double g3 = 1.35 + gainNorm * 2.4;
                    double s1 = st.triode1.process(x * g1, 0.18);
                    s1 = st.dc1.process(st.interLpf1.processLp(st.interHpf1.processHp(s1)));
                    double s2 = st.triode2.process(s1 * g2, -0.24);
                    s2 = st.dc2.process(st.interLpf2.processLp(st.interHpf2.processHp(s2)));
                    double s3 = st.triode3.process(s2 * g3, 0.28) * 0.72; // Cathode-follower compression
                    x = st.dc3.process(st.postPreLpf.processLp(s3));
                    break;
                }
                case 2: // MODERN HIGH-GAIN: 4-stage cascaded triode + 39k cold clipper asymmetry
                {
                    const double g1 = 4.6 + gainNorm * 14.0;
                    const double g2 = 4.0 + gainNorm * 11.5;
                    const double g3 = 3.6 + gainNorm * 8.6;
                    const double g4 = 2.8 + gainNorm * 4.8;
                    double s1 = st.triode1.process(x * g1, 0.14);
                    s1 = st.dc1.process(st.interLpf1.processLp(st.interHpf1.processHp(s1)));
                    double s2 = st.triode2.process(s1 * g2, 0.28);
                    s2 = st.dc2.process(st.interLpf2.processLp(st.interHpf2.processHp(s2)));
                    // Iconic 39k cold-clipper asymmetric stage
                    double s3 = st.triode3.process(s2 * g3, -0.58);
                    s3 = st.dc3.process(st.interLpf3.processLp(s3));
                    double s4 = st.triode4.process(s3 * g4, 0.22) * 0.72;
                    // Post-preamp tight sub-rumble coupling cap (keeps palm mutes razor-tight)
                    x = st.dc4.process(st.postPreLpf.processLp(st.interHpf3.processHp(s4)));
                    break;
                }
                case 3: // BOUTIQUE VOX: Class-A EL84 chime & touch-sensitive even-harmonic breakup
                {
                    const double g1 = 1.20 + gainNorm * 3.8;
                    const double g2 = 1.15 + gainNorm * 3.0;
                    double s1 = st.triode1.process(x * g1, 0.34); // Strong Class-A 2nd harmonic chime
                    s1 = st.dc1.process(st.interLpf1.processLp(st.interHpf1.processHp(s1)));
                    double s2 = st.triode2.process(s1 * g2, -0.26) * 0.76;
                    x = st.dc2.process(st.postPreLpf.processLp(s2));
                    break;
                }
                case 4: // BASS SVT: Deep punchy 12AX7 + 12AU7 bass tube stack with full 60 Hz fundamental
                default:
                {
                    const double g1 = 1.10 + gainNorm * 3.2;
                    const double g2 = 1.00 + gainNorm * 2.3;
                    double s1 = st.triode1.process(x * g1, 0.16);
                    s1 = st.dc1.process(st.interLpf1.processLp(st.interHpf1.processHp(s1)));
                    double s2 = st.triode2.process(s1 * g2, -0.12) * 0.80;
                    x = st.dc2.process(st.postPreLpf.processLp(s2));
                    break;
                }
            }

            // Stage D: Interactive 3-Band Tone Stack
            x = st.tsBass.process(x);
            x = st.tsMid.process(x);
            x = st.tsTreble.process(x);

            // Stage E: Virtual Power Amp Tube Saturation + Power Supply Sag
            const double pIn = x * powerDrive;
            const double absP = std::min(4.0, std::abs(pIn));
            const double sagC = (absP > st.sagEnv) ? sagAttCoeff : sagRelCoeff;
            st.sagEnv += sagC * (absP - st.sagEnv);

            const double sagGain = 1.0 / (1.0 + sagStrength * st.sagEnv * 0.65);
            const double sagBias = (ampModel == 3 ? 0.18 : 0.06) + 0.14 * masterNorm * std::min(1.5, st.sagEnv);
            double pOut = st.powerTube.process(pIn * sagGain, sagBias) * powerMakeup;
            pOut = st.powerDc.process(pOut);

            if (ch == 0)
            {
                const double sDb = std::max(0.0, -20.0 * std::log10(std::max(0.1, sagGain)));
                if (sDb > maxSagDb)
                    maxSagDb = sDb;
            }

            data[i] = static_cast<float>(pOut);
        }
    }

    activeOs->processSamplesDown(baseBlock);

    // 3. Dual Cabinet IR Mixer + Per-Cab HPF/LPF + Mic Air + Stereo Room Mic + Output Trim + Power Crossfade
    for (int c = 0; c < 2; ++c)
    {
        cabAHpfFilter[static_cast<size_t>(c)].setHighpass(baseSampleRate, cabAHpfHz, 0.7071);
        cabALpfFilter[static_cast<size_t>(c)].setLowpass(baseSampleRate, cabALpfHz, 0.7071);
        cabBHpfFilter[static_cast<size_t>(c)].setHighpass(baseSampleRate, cabBHpfHz, 0.7071);
        cabBLpfFilter[static_cast<size_t>(c)].setLowpass(baseSampleRate, cabBLpfHz, 0.7071);

        // Mic Distance / Air: pulling mic back reduces close-mic proximity boom and opens top air
        cabAirLowShelf[static_cast<size_t>(c)].setShelf(baseSampleRate, 125.0, 0.7071, -2.8 * cabAir01, false);
        cabAirHighShelf[static_cast<size_t>(c)].setShelf(baseSampleRate, 4800.0, 0.7071, 3.2 * cabAir01, true);
    }

    const float powerTarget = powerOn ? 1.0f : 0.0f;
    const float powerSmStep = static_cast<float>(smoothStepCoeff(0.006, baseSampleRate));
    const double cabTarget = cabEnabled ? 1.0 : 0.0;

    double outPeakL = 0.0, outPeakR = 0.0;
    int specPos = specWritePos.load(std::memory_order_relaxed);

    for (int i = 0; i < safeSamples; ++i)
    {
        cabBlendSm   += paramSmCoeff * (cabBlendTarget - cabBlendSm);
        roomMixSm    += paramSmCoeff * (roomMixTarget - roomMixSm);
        cabOnSm      += paramSmCoeff * (cabTarget - cabOnSm);
        outputGainSm += paramSmCoeff * (outputLin - outputGainSm);
        powerMixSmooth += powerSmStep * (powerTarget - powerMixSmooth);

        const float ampL = static_cast<float>(postOsDcBlock[0].process(
            nfbPresenceBase[0].process(nfbDepthBase[0].process(static_cast<double>(workBuffer.getSample(0, i))))));
        const float ampR = static_cast<float>(postOsDcBlock[1].process(
            nfbPresenceBase[1].process(nfbDepthBase[1].process(static_cast<double>(workBuffer.getSample(1, i))))));

        float wetL = ampL;
        float wetR = ampR;

        if (cabOnSm > 1.0e-4)
        {
            const float b = static_cast<float>(cabBlendSm);
            const float a = 1.0f - b;

            float cabOutL = 0.0f;
            float cabOutR = 0.0f;

            if (a > 1.0e-4f)
            {
                float cAL = convA.processSample(0, ampL);
                float cAR = convA.processSample(1, ampR);
                cAL = static_cast<float>(cabALpfFilter[0].process(cabAHpfFilter[0].process(static_cast<double>(cAL))));
                cAR = static_cast<float>(cabALpfFilter[1].process(cabAHpfFilter[1].process(static_cast<double>(cAR))));
                cabOutL += a * cAL;
                cabOutR += a * cAR;
            }
            else
            {
                convA.pushSampleOnly(0, ampL);
                convA.pushSampleOnly(1, ampR);
            }

            if (b > 1.0e-4f)
            {
                float cBL = convB.processSample(0, ampL);
                float cBR = convB.processSample(1, ampR);
                cBL = static_cast<float>(cabBLpfFilter[0].process(cabBHpfFilter[0].process(static_cast<double>(cBL)))) * cabBPhaseSign;
                cBR = static_cast<float>(cabBLpfFilter[1].process(cabBHpfFilter[1].process(static_cast<double>(cBR)))) * cabBPhaseSign;
                cabOutL += b * cBL;
                cabOutR += b * cBR;
            }
            else
            {
                convB.pushSampleOnly(0, ampL);
                convB.pushSampleOnly(1, ampR);
            }

            convA.advanceCrossfade();
            convB.advanceCrossfade();

            // Mic Distance / Air
            cabOutL = static_cast<float>(cabAirHighShelf[0].process(cabAirLowShelf[0].process(static_cast<double>(cabOutL))));
            cabOutR = static_cast<float>(cabAirHighShelf[1].process(cabAirLowShelf[1].process(static_cast<double>(cabOutR))));

            const float cm = static_cast<float>(cabOnSm);
            wetL = ampL * (1.0f - cm) + cabOutL * cm;
            wetR = ampR * (1.0f - cm) + cabOutR * cm;
        }

        // Stereo Studio Room Mic Ambience
        if (roomMixSm > 1.0e-4)
        {
            float rmL = 0.0f, rmR = 0.0f;
            roomEngine.processSample(wetL, wetR, rmL, rmR);
            const float rm = static_cast<float>(roomMixSm) * 0.65f;
            wetL += rmL * rm;
            wetR += rmR * rm;
        }

        wetL *= static_cast<float>(outputGainSm);
        wetR *= static_cast<float>(outputGainSm);

        // Exact-PDC dry bypass crossfade
        if (!powerOn && powerMixSmooth < 1.0e-4f)
            powerMixSmooth = 0.0f;
        else if (powerOn && powerMixSmooth > 0.9999f)
            powerMixSmooth = 1.0f;

        int rdPos = dryDelayWritePos - safeSamples + i - latency;
        while (rdPos < 0) rdPos += dryDelaySize;
        rdPos %= dryDelaySize;
        const float dryL = dryDelayBuf[0][static_cast<size_t>(rdPos)];
        const float dryR = dryDelayBuf[1][static_cast<size_t>(rdPos)];

        const float finalL = dryL * (1.0f - powerMixSmooth) + wetL * powerMixSmooth;
        const float finalR = dryR * (1.0f - powerMixSmooth) + wetR * powerMixSmooth;

        buffer.setSample(0, i, finalL);
        if (numCh > 1)
            buffer.setSample(1, i, finalR);

        outPeakL = std::max(outPeakL, static_cast<double>(std::abs(finalL)));
        outPeakR = std::max(outPeakR, static_cast<double>(std::abs(finalR)));

        // Push to lock-free post-amp spectrum ring
        specRing[static_cast<size_t>(specPos)] = 0.5f * (finalL + finalR);
        specPos = (specPos + 1) & (kSpecFftSize - 1);
    }

    specWritePos.store(specPos, std::memory_order_release);

    meterInDbL.store(static_cast<float>(fastPeakToDb(inPeakL)), std::memory_order_relaxed);
    meterInDbR.store(static_cast<float>(fastPeakToDb(inPeakR)), std::memory_order_relaxed);
    meterOutDbL.store(static_cast<float>(fastPeakToDb(outPeakL)), std::memory_order_relaxed);
    meterOutDbR.store(static_cast<float>(fastPeakToDb(outPeakR)), std::memory_order_relaxed);
    meterSagDb.store(static_cast<float>(std::clamp(maxSagDb, 0.0, 12.0)), std::memory_order_relaxed);
    meterGrDb.store(static_cast<float>(std::clamp(std::max(maxGateGrDb, maxSagDb), 0.0, 24.0)), std::memory_order_relaxed);
    meterGateOpen.store(gateIsOpen, std::memory_order_relaxed);
}

//==============================================================================
// Metering & OLED Visualization Data
//==============================================================================
MeterSnapshot Processor::getMeterSnapshot() const noexcept
{
    MeterSnapshot m;
    m.inDbL = meterInDbL.load(std::memory_order_relaxed);
    m.inDbR = meterInDbR.load(std::memory_order_relaxed);
    m.outDbL = meterOutDbL.load(std::memory_order_relaxed);
    m.outDbR = meterOutDbR.load(std::memory_order_relaxed);
    m.grDb = meterGrDb.load(std::memory_order_relaxed);
    m.sagDb = meterSagDb.load(std::memory_order_relaxed);
    m.gateOpen = meterGateOpen.load(std::memory_order_relaxed);
    m.customCabAActive = customCabAActive.load(std::memory_order_relaxed);
    m.customCabBActive = customCabBActive.load(std::memory_order_relaxed);
    return m;
}

void Processor::computeCombinedResponseCurve(const CurveParams& p,
                                             std::array<float, kCurvePoints>& toneDbOut,
                                             std::array<float, kCurvePoints>& totalDbOut) const noexcept
{
    const double sr = std::max(8000.0, baseSampleRate);
    nbundle::dsp::Biquad64 brightShelf, tsBass, tsMid, tsTreble, nfbPres, nfbDepth;
    configureToneBiquadsForPlot(sr, p.ampModel, p.bass, p.mid, p.treble, p.presence, p.depth, p.bright,
                                brightShelf, tsBass, tsMid, tsTreble, nfbPres, nfbDepth);

    nbundle::dsp::Biquad64 hpfA, lpfA, hpfB, lpfB, airLo, airHi;
    hpfA.setHighpass(sr, std::clamp(static_cast<double>(p.cabAHpf), 40.0, 300.0), 0.7071);
    lpfA.setLowpass(sr,  std::clamp(static_cast<double>(p.cabALpf), 3000.0, 16000.0), 0.7071);
    hpfB.setHighpass(sr, std::clamp(static_cast<double>(p.cabBHpf), 40.0, 300.0), 0.7071);
    lpfB.setLowpass(sr,  std::clamp(static_cast<double>(p.cabBLpf), 3000.0, 16000.0), 0.7071);
    const double air01 = std::clamp(static_cast<double>(p.cabAir) * 0.01, 0.0, 1.0);
    airLo.setShelf(sr, 125.0, 0.7071, -2.8 * air01, false);
    airHi.setShelf(sr, 4800.0, 0.7071, 3.2 * air01, true);

    std::shared_ptr<CabIrData> cA, cB;
    {
        std::lock_guard<std::mutex> lock(customIrMutex);
        cA = customCabA;
        cB = customCabB;
    }

    const auto& respA = (cA != nullptr)
        ? cA->curveResponse
        : builtInCabs[static_cast<size_t>(std::clamp(p.cabA, 0, params::kCabCount - 1))].curveResponse;
    const auto& respB = (cB != nullptr)
        ? cB->curveResponse
        : builtInCabs[static_cast<size_t>(std::clamp(p.cabB, 0, params::kCabCount - 1))].curveResponse;

    const float blend = std::clamp(p.cabBlend * 0.01f, 0.0f, 1.0f);
    const float wA = 1.0f - blend;
    const float wB = blend * (p.cabBPhase ? -1.0f : 1.0f);

    for (int i = 0; i < kCurvePoints; ++i)
    {
        const double f = static_cast<double>(curveIndexToFreq(i));
        double toneMag = brightShelf.magnitudeAt(f, sr)
                       * tsBass.magnitudeAt(f, sr)
                       * tsMid.magnitudeAt(f, sr)
                       * tsTreble.magnitudeAt(f, sr)
                       * nfbPres.magnitudeAt(f, sr)
                       * nfbDepth.magnitudeAt(f, sr);

        const float toneDb = static_cast<float>(20.0 * std::log10(std::max(1.0e-5, toneMag)));
        toneDbOut[static_cast<size_t>(i)] = toneDb;

        if (!p.cabOn)
        {
            totalDbOut[static_cast<size_t>(i)] = toneDb;
            continue;
        }

        const float filtA = static_cast<float>(hpfA.magnitudeAt(f, sr) * lpfA.magnitudeAt(f, sr));
        const float filtB = static_cast<float>(hpfB.magnitudeAt(f, sr) * lpfB.magnitudeAt(f, sr));
        const std::complex<float> combinedCab = respA[static_cast<size_t>(i)] * (wA * filtA)
                                              + respB[static_cast<size_t>(i)] * (wB * filtB);
        const double airMag = airLo.magnitudeAt(f, sr) * airHi.magnitudeAt(f, sr);
        const double cabMag = static_cast<double>(std::abs(combinedCab)) * airMag;
        const float totalDb = static_cast<float>(20.0 * std::log10(std::max(1.0e-5, toneMag * cabMag)));
        totalDbOut[static_cast<size_t>(i)] = totalDb;
    }
}

void Processor::getLiveSpectrumDb(std::array<float, kCurvePoints>& specDbOut) noexcept
{
    std::array<float, kSpecFftSize * 2> fftData {};
    const int pos = specWritePos.load(std::memory_order_acquire);
    for (int i = 0; i < kSpecFftSize; ++i)
    {
        const float s = specRing[static_cast<size_t>((pos + i) & (kSpecFftSize - 1))];
        const float win = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(i) / static_cast<float>(kSpecFftSize - 1));
        fftData[static_cast<size_t>(i)] = s * win;
    }

    specFft.performFrequencyOnlyForwardTransform(fftData.data());

    const float sr = static_cast<float>(std::max(8000.0, baseSampleRate));
    const float invNorm = 2.0f / static_cast<float>(kSpecFftSize);

    for (int i = 0; i < kCurvePoints; ++i)
    {
        const float freq = curveIndexToFreq(i);
        const float binF = std::clamp(freq * static_cast<float>(kSpecFftSize) / sr, 1.0f, static_cast<float>(kSpecFftSize / 2 - 2));
        const int b0 = static_cast<int>(std::floor(binF));
        const float frac = binF - static_cast<float>(b0);
        const float mag = (fftData[static_cast<size_t>(b0)] * (1.0f - frac) + fftData[static_cast<size_t>(b0 + 1)] * frac) * invNorm;
        const float db = std::clamp(20.0f * std::log10(std::max(1.0e-5f, mag)), -72.0f, 6.0f);

        auto& sm = smoothedSpecDb[static_cast<size_t>(i)];
        sm = (db > sm) ? (sm + 0.45f * (db - sm)) : (sm + 0.16f * (db - sm));
        specDbOut[static_cast<size_t>(i)] = sm;
    }
}
} // namespace NAmp

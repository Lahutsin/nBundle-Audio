#pragma once

#include "NBundleDsp.h"

namespace nbundle::tube
{
enum Mode { off, colour, line, variMu }; // nComp selects Vari-Mu via its existing MU topology.
enum Voice { vintage, stock, modern };

struct Ids
{
    const char *mode, *voice, *drive, *headroom, *balance, *inputIron, *outputIron;
    const char *nfb = nullptr, *tran = nullptr, *tone = nullptr, *freq = nullptr;
};

struct Settings
{
    int mode = off, voice = stock;
    float drive = 30, headroom = 0, balance = 0, inputIron = 35, outputIron = 25;
    int nfb = 0;
    float tran = 0, tone = 0, freq = 1800;
};

using State = juce::AudioProcessorValueTreeState;

inline void appendParameters(std::vector<std::unique_ptr<juce::RangedAudioParameter>>& params,
                             const Ids& id, const juce::String& prefix, bool perBand)
{
    auto modes = juce::StringArray { "Off", "Color", "Line" };
    if (perBand)
        modes.add("Vari-Mu");
    params.emplace_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { id.mode, 2 }, prefix + "Stage", modes, off));
    params.emplace_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { id.voice, 2 }, prefix + "Voice",
        juce::StringArray { "Vintage", "Stock", "Modern" }, stock));

    auto knob = [&](const char* key, const char* name, float lo, float hi, float def, const char* unit, float step = 0.1f, float skew = 1.0f)
    {
        params.emplace_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { key, 2 }, prefix + name, juce::NormalisableRange<float>(lo, hi, step, skew),
            def, juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    if (perBand) // nComp reuses the original Drive parameter and automation lane.
        knob(id.drive, "Drive", 0, 100, 30, "%");
    knob(id.headroom, "Headroom", -12, 12, 0, "dB");
    knob(id.balance, "H2-H3 Balance", -100, 100, 0, "%");
    knob(id.inputIron, "Input Iron", 0, 100, 35, "%");
    knob(id.outputIron, "Output Iron", 0, 100, 25, "%");
    if (id.nfb)
        params.emplace_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { id.nfb, 2 }, prefix + "NFB",
            juce::StringArray { "Stock", "Drive" }, 0));
    if (id.tran)
        knob(id.tran, "Transient", -100, 100, 0, "%");
    if (id.tone)
        knob(id.tone, "MEQ Tone", -6, 6, 0, "dB");
    if (id.freq)
        knob(id.freq, "MEQ Freq", 200, 8000, 1800, "Hz", 1.0f, 0.38f);
}

template <typename Fn>
inline void forEach(const Ids& id, Settings s, bool perBand, Fn fn)
{
    fn(id.mode, float(s.mode));
    fn(id.voice, float(s.voice));
    if (perBand)
        fn(id.drive, s.drive);
    fn(id.headroom, s.headroom);
    fn(id.balance, s.balance);
    fn(id.inputIron, s.inputIron);
    fn(id.outputIron, s.outputIron);
    if (id.nfb)
        fn(id.nfb, float(s.nfb));
    if (id.tran)
        fn(id.tran, s.tran);
    if (id.tone)
        fn(id.tone, s.tone);
    if (id.freq)
        fn(id.freq, s.freq);
}

// APVTS can retain a previous parameter value when replacing an older, partial tree.
inline void migrate(juce::ValueTree& state, const Ids& ids, bool perBand)
{
    forEach(ids, {}, perBand, [&](const char* id, float value)
    {
        if (!state.getChildWithProperty("id", id).isValid())
            state.appendChild(juce::ValueTree("PARAM", { { "id", id }, { "value", value } }), nullptr);
    });
}

struct Controls
{
    dsp::CachedParam mode, voice, drive, headroom, balance, inputIron, outputIron, nfb, tran, tone, freq;

    void bind(State& state, const Ids& id)
    {
        mode.bind(state, id.mode);
        voice.bind(state, id.voice, stock);
        drive.bind(state, id.drive, 30);
        headroom.bind(state, id.headroom);
        balance.bind(state, id.balance);
        inputIron.bind(state, id.inputIron, 35);
        outputIron.bind(state, id.outputIron, 25);
        if (id.nfb) nfb.bind(state, id.nfb);
        if (id.tran) tran.bind(state, id.tran);
        if (id.tone) tone.bind(state, id.tone);
        if (id.freq) freq.bind(state, id.freq, 1800);
    }

    Settings load() const noexcept
    {
        return { mode.loadInt(), voice.loadInt(), drive.load(), headroom.load(),
                 balance.load(), inputIron.load(), outputIron.load(),
                 nfb.loadInt(), tran.load(), tone.load(), freq.load() };
    }
};

// Remote-cutoff approximation. Rectified excess voltage increases negative grid
// bias. Relative transconductance falls as (1 + bias)^(-slope). At high levels
// the dB slope tends to the selected ratio, and the knee is continuous.
// tran (-100..+100) morphs remote-cutoff onset from plush vintage cushion to tight transient snap.
inline double muReduction(double overDb, double knee, double ratio, double tran = 0.0) noexcept
{
    if (ratio <= 1.0 || overDb <= -0.5 * knee)
        return 0.0;
    if (overDb < 0.5 * knee)
    {
        const double d = overDb + 0.5 * knee;
        overDb = d * d / (2.0 * knee);
    }
    const double t = std::clamp(tran * 0.01, -1.0, 1.0);
    const double cutoffScale = 0.34 * std::exp(-0.95 * t);
    const double curvature = 1.0 + 0.35 * t;
    const double bias = cutoffScale * std::expm1(0.11512925464970229 * std::min(120.0, overDb * curvature));
    return (1.0 - 1.0 / ratio) * (8.685889638065037 / curvature) * std::log1p(bias);
}

inline double tranAttackScale(double tran) noexcept
{
    const double t = std::clamp(tran * 0.01, -1.0, 1.0);
    return t >= 0.0 ? (1.0 + 1.25 * t) : std::exp(1.25 * t);
}

// Slow control capacitor. Only sustained attenuation charges the long tail.
// Short peaks keep their fast release. User-set manual release stays independent.
struct Recovery
{
    double charge = 0, attack = 0, release = 0;
    void prepare(double rate) noexcept
    {
        charge = 0;
        attack = 1 - std::exp(-1 / (rate * 0.24));
        release = 1 - std::exp(-1 / (rate * 1.85));
    }
    double process(double reduction, bool automatic) noexcept
    {
        charge += (reduction > charge ? attack : release) * (reduction - charge);
        return automatic ? std::max(reduction, 0.78 * charge) : reduction;
    }
};

// The two transformer cores integrate the signal at different rates. The
// nonlinear magnetising current depends mostly on low-frequency flux.
struct Core
{
    double flux = 0;
    double process(double x, double coeff, double iron, double excitation) noexcept
    {
        flux += coeff * (x - flux);
        const double field = flux * excitation;
        return x - iron * (0.32 * flux * (1 - 1 / std::sqrt(1 + field * field))
                            + 0.016 * (x - flux));
    }
};

struct Valve
{
    double previous = 0, root = 1, angle = 0, dc = 0, sag = 0, hf = 0, eqIc1 = 0, eqIc2 = 0;
    Core input, output;
    std::array<double, 3> history {};

    // Roll off excitation approaching Nyquist before generating harmonics.
    // The binomial FIR affects the distortion branch only, never the direct
    // signal or the crossover sum. Its cutoff tracks the processing rate.
    double excitation(double x) noexcept
    {
        const double y = (x + history[2] + 3 * (history[0] + history[1])) * 0.125;
        history = { x, history[0], history[1] };
        return y;
    }

    // First-order ADAA for the nonlinear residual only. The odd transfer
    // x/sqrt(1+x^2) has primitive sqrt(1+x^2), the even x^2/(1+x^2)
    // has primitive x-atan(x). Keep the linear path at the current sample
    // so parallel and crossover sums need no extra half-sample offset.
    double residual(double x, double even, double odd) noexcept
    {
        const double r = std::sqrt(1 + x * x);
        const double a = std::atan(x);
        const double mid = (x + previous) * 0.5;
        const double h3 = (x + previous) / (r + root) - mid;
        const double h2 = std::abs(x - previous) < 1.0e-5
                        ? mid * mid / (1 + mid * mid) : 1 - (a - angle) / (x - previous);
        previous = x;
        root = r;
        angle = a;
        return odd * h3 + even * h2;
    }
};

class Stage
{
public:
    void prepare(double rate) noexcept
    {
        sampleRate = std::max(8000.0, rate);
        inPole = 1 - std::exp(-dsp::kTwoPi * 115.0 / sampleRate);
        outPole = 1 - std::exp(-dsp::kTwoPi * 73.0 / sampleRate);
        dcPole = 1 - std::exp(-dsp::kTwoPi * 5.0 / sampleRate);
        hfPole = 1 - std::exp(-dsp::kTwoPi * 14500.0 / sampleRate);
        sagAtk = 1 - std::exp(-1.0 / (sampleRate * 0.018));
        sagRel = 1 - std::exp(-1.0 / (sampleRate * 0.185));
        for (auto* s : { &enable, &drive, &headroom, &balance, &inIron, &outIron, &voice, &nfb, &tone, &freq })
            s->reset(sampleRate, 0.015);
        meq.setUnity();
        lastToneDb = 0.0;
        lastFreqHz = -1.0;
        meqActive = false;
        reset();
    }

    void reset() noexcept
    {
        valves = {};
        first = true;
    }

    void set(Settings s) noexcept
    {
        auto target = [this](juce::SmoothedValue<double>& sm, double v)
        {
            if (first) sm.setCurrentAndTargetValue(v);
            else       sm.setTargetValue(v);
        };
        // Discard old flux and DC memory when re-enabling from a fully
        // inactive state. No reset during a reversed crossfade.
        if (s.mode != off && !first && enable.getCurrentValue() == 0)
            valves = {};
        target(enable, s.mode == off ? 0.0 : 1.0);
        target(drive, s.drive * 0.01);
        target(headroom, dsp::dbToLin(-s.headroom));
        target(balance, s.balance * 0.01);
        target(inIron, s.inputIron * 0.01);
        target(outIron, s.outputIron * 0.01);
        target(voice, double(stock - s.voice));
        target(nfb, s.nfb != 0 ? 1.0 : 0.0);
        target(tone, s.tone);
        target(freq, std::clamp(double(s.freq), 200.0, 8000.0));
        first = false;
    }

    // Advance once per frame, including mono and single-channel M/S processing.
    double advance() noexcept
    {
        const double mix = enable.getNextValue();
        if (mix == 0 && !enable.isSmoothing())
            return 0;
        const double v = voice.getNextValue();
        amount = drive.getNextValue();
        const double b = balance.getNextValue();
        nfbAmount = nfb.getNextValue();
        const double nfbDrive = 1.0 + 0.7782794 * nfbAmount; // +5.0 dB open-loop slam
        const double ironDrive = 1.0 + 0.45 * nfbAmount;
        const double ironBase = std::max(amount, 0.25 * nfbAmount);
        inputLevel = inIron.getNextValue() * ironBase * ironDrive * (1 + 0.28 * v);
        outputLevel = outIron.getNextValue() * ironBase * ironDrive * (1 + 0.28 * v);
        excitation = (0.65 + 4.35 * amount) * (1 + 0.32 * v) * nfbDrive;
        intensity = excitation * headroom.getNextValue();
        effAmount = std::min(1.0, amount * (1.0 + 0.58 * nfbAmount) + 0.24 * nfbAmount);
        nfbMakeup = 1.0 + 0.36 * nfbAmount * (0.35 + 0.65 * effAmount);
        sagDepth = nfbAmount * (1.65 + 0.55 * std::max(0.0, v));
        hfDamp = 0.14 * nfbAmount * effAmount;
        even = 0.19 * (1 - b) * (1 + 0.32 * v) * (1.0 + 0.35 * nfbAmount);
        odd = 0.58 + 0.40 * b;

        const double tDb = tone.getNextValue();
        const double fHz = freq.getNextValue();
        meqActive = std::abs(tDb) >= 1.0e-4;
        if (meqActive && (std::abs(tDb - lastToneDb) > 1.0e-5 || std::abs(fHz - lastFreqHz) > 1.0e-3))
        {
            lastToneDb = tDb;
            lastFreqHz = fHz;
            const double q = tDb >= 0.0 ? (0.55 + 0.05 * tDb) : (0.95 + 0.10 * (-tDb));
            meq.setPeak(sampleRate, fHz, q, tDb);
        }
        else if (!meqActive)
        {
            lastToneDb = 0.0;
            meq.m1 = 0.0;
        }
        return mix;
    }

    double process(double dry, double gain, int ch) noexcept
    {
        auto& valve = valves[static_cast<size_t>(ch)];
        const double x = valve.input.process(dry, inPole, inputLevel, excitation);
        // Attenuation changes tube operating point. Headroom only drives the
        // later stages, so it cannot push the sidechain into more compression.
        const double linear = x * gain;
        const double env = std::abs(linear);
        valve.sag += (env > valve.sag ? sagAtk : sagRel) * (env - valve.sag);
        const double sagMod = sagDepth * valve.sag;
        const double bias = std::clamp(1 - gain, 0.0, 1.0);
        const double scale = intensity * (1 + 0.35 * bias) * (1.0 + sagMod);
        const double sagAmount = std::min(1.12, effAmount * (1.0 + 0.38 * sagMod));
        const double delta = valve.residual(valve.excitation(linear) * scale,
                                            even * (1 - 0.35 * bias) * (1.0 + 0.25 * sagMod),
                                            odd) / scale;
        valve.dc += dcPole * (delta - valve.dc);
        double y = (linear + sagAmount * (delta - valve.dc)) * nfbMakeup;
        if (hfDamp > 0.0)
        {
            valve.hf += hfPole * (y - valve.hf);
            y -= hfDamp * (y - valve.hf);
        }
        if (meqActive)
        {
            const double v3 = y - valve.eqIc2;
            const double v1 = meq.a1 * valve.eqIc1 + meq.a2 * v3;
            const double v2 = valve.eqIc2 + meq.a2 * valve.eqIc1 + meq.a3 * v3;
            valve.eqIc1 = 2.0 * v1 - valve.eqIc1;
            valve.eqIc2 = 2.0 * v2 - valve.eqIc2;
            y += meq.m1 * v1;
        }
        else if (std::abs(valve.eqIc1) + std::abs(valve.eqIc2) > 1.0e-12)
        {
            valve.eqIc1 *= 0.995;
            valve.eqIc2 *= 0.995;
        }
        return valve.output.process(y, outPole, outputLevel, intensity);
    }

private:
    std::array<Valve, 2> valves {};
    juce::SmoothedValue<double> enable, drive, headroom, balance, inIron, outIron, voice, nfb, tone, freq;
    dsp::TptSvf64 meq {};
    double sampleRate = 48000.0;
    double inPole = 0, outPole = 0, dcPole = 0, hfPole = 0, sagAtk = 0, sagRel = 0;
    double amount = 0, effAmount = 0, nfbAmount = 0, nfbMakeup = 1, sagDepth = 0, hfDamp = 0;
    double inputLevel = 0, outputLevel = 0;
    double excitation = 1, intensity = 1, even = 0, odd = 0;
    double lastToneDb = 0, lastFreqHz = -1;
    bool meqActive = false;
    bool first = true;
};
} // namespace nbundle::tube

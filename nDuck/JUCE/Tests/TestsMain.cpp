// nDuck console tests: curve model and DSP engine.
// Run: ./JUCE/build/nDuckTests_artefacts/Release/nDuckTests  (exit code != 0 on failure)

#include <cmath>
#include <cstdio>
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>
#include "DuckCurve.h"
#include "DuckEngine.h"

using NDuck::DuckCurve;
using NDuck::DuckEngine;

namespace
{
int checks = 0;
int failures = 0;

void expect(bool condition, const juce::String& message)
{
    ++checks;
    if (!condition)
    {
        ++failures;
        std::printf("  FAIL: %s\n", message.toRawUTF8());
    }
}

void expectNear(double actual, double expected, double tolerance, const juce::String& message)
{
    expect(std::abs(actual - expected) <= tolerance,
           message + " (expected " + juce::String(expected, 6) + ", got " + juce::String(actual, 6) + ")");
}

int shapeIndex(const char* name)
{
    const auto& shapes = DuckCurve::getFactoryShapes();
    for (int i = 0; i < static_cast<int>(shapes.size()); ++i)
        if (juce::String(shapes[static_cast<size_t>(i)].name) == name)
            return i;
    return 0;
}

void run(const char* name, const std::function<void()>& test)
{
    const int before = failures;
    test();
    std::printf("%s %s\n", failures == before ? "[ OK ]" : "[FAIL]", name);
}

constexpr double kSampleRate = 48000.0;
constexpr double kBpm = 120.0;
constexpr int kSamplesPerQuarter = 24000; // 48 kHz at 120 BPM

struct EngineRig
{
    DuckEngine engine;
    DuckCurve curve;

    explicit EngineRig(const DuckCurve& c) : curve(c)
    {
        engine.prepare(kSampleRate);
        DuckCurve::Lut lut;
        curve.renderLut(lut);
        engine.setLut(lut);
    }

    /** Processes a DC signal of 1.0 and returns the gain per sample. */
    std::vector<float> render(int numSamples, DuckEngine::Settings settings, bool playing, int blockSize = 512,
                              const juce::MidiBuffer* midiForFirstBlock = nullptr,
                              const std::function<void(juce::AudioBuffer<float>&, int)>& sidechainFill = {})
    {
        std::vector<float> out;
        double ppq = 0.0;

        for (int start = 0; start < numSamples; start += blockSize)
        {
            const int n = juce::jmin(blockSize, numSamples - start);
            juce::AudioBuffer<float> buffer(2, n);
            for (int ch = 0; ch < 2; ++ch)
                juce::FloatVectorOperations::fill(buffer.getWritePointer(ch), 1.0f, n);

            juce::AudioBuffer<float> sidechain(1, n);
            sidechain.clear();
            if (sidechainFill)
                sidechainFill(sidechain, start);

            DuckEngine::Transport transport;
            transport.isPlaying = playing;
            transport.hasPpq = playing;
            transport.ppqPosition = ppq;
            transport.bpm = kBpm;

            juce::MidiBuffer empty;
            const auto& midi = (start == 0 && midiForFirstBlock != nullptr) ? *midiForFirstBlock : empty;
            engine.process(buffer, sidechainFill ? &sidechain : nullptr, midi, settings, transport);

            for (int i = 0; i < n; ++i)
                out.push_back(buffer.getSample(0, i));

            ppq += static_cast<double>(n) / static_cast<double>(kSamplesPerQuarter);
        }

        return out;
    }
};

DuckEngine::Settings dryTestSettings()
{
    DuckEngine::Settings s;
    s.cycleQuarterNotes = 1.0;
    s.depth = 1.0f;
    s.smoothMs = 0.0f;
    s.fadeMs = 0.0f; // most tests check the raw curve; fade has its own tests
    s.mix = 1.0f;
    return s;
}
} // namespace

int main()
{
    std::printf("nDuck tests\n");

    run("curve: endpoints and tension shaping", []
    {
        const auto pump = DuckCurve::fromShape(shapeIndex("Classic Pump"));
        expectNear(pump.evaluate(0.0f), 0.0, 1e-6, "pump starts ducked");
        expectNear(pump.evaluate(1.0f), 1.0, 1e-6, "pump ends open");

        expectNear(DuckCurve::shapeSegment(0.5f, 0.0f), 0.5, 1e-6, "zero tension is linear");
        expect(DuckCurve::shapeSegment(0.5f, 0.5f) < 0.5f, "positive tension starts slowly");
        expect(DuckCurve::shapeSegment(0.5f, -0.5f) > 0.5f, "negative tension starts fast");

        for (float tension : { -1.0f, -0.3f, 0.0f, 0.4f, 1.0f })
        {
            float previous = -1.0f;
            bool monotonic = true, inRange = true;
            for (int i = 0; i <= 200; ++i)
            {
                const float v = DuckCurve::shapeSegment(static_cast<float>(i) / 200.0f, tension);
                monotonic = monotonic && v >= previous - 1e-6f;
                inRange = inRange && v >= -1e-6f && v <= 1.0f + 1e-6f;
                previous = v;
            }
            expect(monotonic && inRange, "segment shape monotonic and bounded, tension " + juce::String(tension));
        }
    });

    run("curve: vertical steps", []
    {
        const auto cut = DuckCurve::fromShape(shapeIndex("Hard Cut"));
        expectNear(cut.evaluate(0.29f), 0.0, 1e-6, "before the step");
        expectNear(cut.evaluate(0.30f), 1.0, 1e-6, "at the step takes the later point");
        expectNear(cut.evaluate(0.31f), 1.0, 1e-6, "after the step");

        const auto gate = DuckCurve::fromShape(shapeIndex("Gate 1/16"));
        expectNear(gate.evaluate(0.05f), 1.0, 1e-6, "gate open in first half of a step");
        expectNear(gate.evaluate(0.2f), 0.0, 1e-6, "gate closed in second half of a step");
        expectNear(gate.evaluate(0.3f), 1.0, 1e-6, "gate reopens on the next step");
    });

    run("curve: invert and flip", []
    {
        for (const char* name : { "Classic Pump", "Sine Dip", "Hold & Release", "Soft Swell" })
        {
            const auto original = DuckCurve::fromShape(shapeIndex(name));
            auto inverted = original;
            inverted.invert();
            auto flipped = original;
            flipped.flipHorizontally();

            double maxInvertError = 0.0, maxFlipError = 0.0;
            for (int i = 1; i < 100; ++i)
            {
                const float x = static_cast<float>(i) / 100.0f + 0.0013f;
                maxInvertError = juce::jmax(maxInvertError, static_cast<double>(std::abs(inverted.evaluate(x) - (1.0f - original.evaluate(x)))));
                maxFlipError = juce::jmax(maxFlipError, static_cast<double>(std::abs(flipped.evaluate(x) - original.evaluate(1.0f - x))));
            }

            expectNear(maxInvertError, 0.0, 1e-5, juce::String("invert matches 1 - y for ") + name);
            expectNear(maxFlipError, 0.0, 1e-4, juce::String("flip matches y(1 - x) for ") + name);
        }
    });

    run("curve: editing keeps ordering", []
    {
        DuckCurve curve({ { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } });
        const int a = curve.addPoint(0.5f, 0.5f);
        const int b = curve.addPoint(0.25f, 0.2f);
        expect(a == 1 && b == 1 && curve.getNumPoints() == 4, "points are inserted in x order");

        const auto moved = curve.movePoint(1, 0.9f, 1.5f);
        expectNear(moved.x, 0.5, 1e-6, "point cannot pass its right neighbour");
        expectNear(moved.y, 1.0, 1e-6, "y is clamped");

        const auto first = curve.movePoint(0, 0.3f, 0.4f);
        expectNear(first.x, 0.0, 1e-6, "first point stays at x = 0");

        expect(!curve.removePoint(0), "first point cannot be removed");
        expect(!curve.removePoint(curve.getNumPoints() - 1), "last point cannot be removed");
        expect(curve.removePoint(1) && curve.getNumPoints() == 3, "inner point can be removed");

        DuckCurve full;
        for (int i = 0; i < 200; ++i)
            full.addPoint(static_cast<float>(i) / 200.0f, 0.5f);
        expect(full.getNumPoints() == DuckCurve::kMaxPoints, "point count is capped");
    });

    run("curve: value tree round trip", []
    {
        auto curve = DuckCurve::fromShape(shapeIndex("Double Pump"));
        curve.setTension(1, 0.33f);
        const auto restored = DuckCurve::fromValueTree(curve.toValueTree());
        expect(restored == curve, "curve survives serialisation");

        const auto fallback = DuckCurve::fromValueTree(juce::ValueTree("Nope"));
        expect(fallback.getNumPoints() >= 2, "invalid tree gives a usable default");
    });

    run("engine: sync follows host position", []
    {
        EngineRig rig(DuckCurve::fromShape(shapeIndex("Sine Dip")));
        const auto gains = rig.render(kSamplesPerQuarter * 2, dryTestSettings(), true);

        double maxError = 0.0;
        for (size_t n = 0; n < gains.size(); n += 97)
        {
            const float phase = static_cast<float>(std::fmod(static_cast<double>(n) / kSamplesPerQuarter, 1.0));
            maxError = juce::jmax(maxError, static_cast<double>(std::abs(gains[n] - rig.curve.evaluate(phase))));
        }

        expectNear(maxError, 0.0, 5e-3, "output gain equals curve(ppq / cycle)");
    });

    run("engine: offset shifts the curve", []
    {
        EngineRig rig(DuckCurve::fromShape(shapeIndex("Sine Dip")));
        auto settings = dryTestSettings();
        settings.offset = 0.25f;
        const auto gains = rig.render(1024, settings, true);
        expectNear(gains[0], rig.curve.evaluate(0.25f), 2e-3, "sample 0 reads curve(0.25)");
    });

    run("engine: depth, mix and power", []
    {
        const auto curve = DuckCurve::fromShape(shapeIndex("Sine Dip"));

        {
            EngineRig rig(curve);
            auto s = dryTestSettings();
            s.depth = 0.0f;
            const auto gains = rig.render(4096, s, true);
            expectNear(*std::min_element(gains.begin(), gains.end()), 1.0, 1e-6, "depth 0 is transparent");
        }
        {
            EngineRig rig(curve);
            auto s = dryTestSettings();
            s.power = false;
            const auto gains = rig.render(kSamplesPerQuarter, s, true);
            expectNear(*std::min_element(gains.begin(), gains.end()), 1.0, 1e-6, "power off is transparent");
        }
        {
            EngineRig rig(curve);
            auto s = dryTestSettings();
            s.mix = 0.5f;
            const auto gains = rig.render(kSamplesPerQuarter, s, true);
            const size_t middle = kSamplesPerQuarter / 2;
            expectNear(gains[middle], 0.5, 2e-3, "mix 50 % halves the reduction at the bottom of the dip");
        }
        {
            EngineRig rig(curve);
            auto s = dryTestSettings();
            s.outputDb = -6.0f;
            s.depth = 0.0f;
            const auto gains = rig.render(512, s, true);
            expectNear(gains[100], juce::Decibels::decibelsToGain(-6.0f), 1e-5, "output gain applies");
        }
    });

    run("engine: smoothing removes the step and enforces anti-click floor at 0 ms", []
    {
        EngineRig rig(DuckCurve::fromShape(shapeIndex("Hard Cut")));
        auto s = dryTestSettings();
        s.smoothMs = 2.0f;
        const auto gains = rig.render(kSamplesPerQuarter, s, true);

        float maxJump = 0.0f;
        for (size_t i = 1; i < gains.size(); ++i)
            maxJump = juce::jmax(maxJump, std::abs(gains[i] - gains[i - 1]));

        expect(maxJump < 0.02f, "largest per-sample change with 2 ms smoothing is small, got " + juce::String(maxJump));

        EngineRig rigZero(DuckCurve::fromShape(shapeIndex("Hard Cut")));
        auto sZero = dryTestSettings();
        sZero.smoothMs = 0.0f;
        const auto gainsZero = rigZero.render(kSamplesPerQuarter, sZero, true);
        float maxJumpZero = 0.0f;
        for (size_t i = 1; i < gainsZero.size(); ++i)
            maxJumpZero = juce::jmax(maxJumpZero, std::abs(gainsZero[i] - gainsZero[i - 1]));
        expect(maxJumpZero < 0.08f, "0.35 ms anti-click slew floor prevents 1-sample click steps at smoothMs=0, got " + juce::String(maxJumpZero));
    });

    run("fade: SYNC reaches the next cycle smoothly, exactly on the beat", []
    {
        // Classic Pump jumps from 1 (end of cycle) to 0 (start). With Fade the gain must glide
        // down before the beat and be at curve(0) on the beat, with no step anywhere.
        EngineRig rig(DuckCurve::fromShape(shapeIndex("Classic Pump")));
        auto s = dryTestSettings();
        s.fadeMs = 10.0f;
        const auto gains = rig.render(kSamplesPerQuarter * 3, s, true);

        float maxStep = 0.0f;
        for (size_t i = 1; i < gains.size(); ++i)
            maxStep = juce::jmax(maxStep, std::abs(gains[i] - gains[i - 1]));

        const size_t beat = kSamplesPerQuarter * 2;
        expect(maxStep < 0.02f, "no step anywhere with 10 ms fade, largest step " + juce::String(maxStep));
        expectNear(gains[beat], 0.0, 8e-3, "gain is fully down on the beat (within 0.35 ms slew)");
        expectNear(gains[beat - 480 - 10], 1.0, 2e-3, "full level until the fade starts 10 ms before the beat");
        expect(gains[beat - 240] < 0.6f && gains[beat - 240] > 0.4f, "halfway down 5 ms before the beat, got " + juce::String(gains[beat - 240]));
    });

    run("fade: MIDI hit glides into the curve instead of stepping", []
    {
        EngineRig rig(DuckCurve::fromShape(shapeIndex("Classic Pump")));
        auto s = dryTestSettings();
        s.mode = NDuck::params::TriggerMode::midi;
        s.fadeMs = 5.0f;

        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.9f), 100);
        const auto gains = rig.render(kSamplesPerQuarter, s, true, 512, &midi);

        float maxStep = 0.0f;
        for (size_t i = 1; i < gains.size(); ++i)
            maxStep = juce::jmax(maxStep, std::abs(gains[i] - gains[i - 1]));

        expectNear(gains[100], 1.0, 1e-3, "starts from the previous level on the hit");
        expect(maxStep < 0.02f, "no step after the hit, largest step " + juce::String(maxStep));
    });

    run("engine: free-runs when the transport is stopped", []
    {
        EngineRig rig(DuckCurve::fromShape(shapeIndex("Sine Dip")));
        const auto gains = rig.render(kSamplesPerQuarter, dryTestSettings(), false);
        expectNear(gains[kSamplesPerQuarter / 2], 0.0, 2e-3, "dip reached half a cycle after start");
    });

    run("engine: MIDI note restarts the curve", []
    {
        EngineRig rig(DuckCurve::fromShape(shapeIndex("Classic Pump")));
        auto s = dryTestSettings();
        s.mode = NDuck::params::TriggerMode::midi;

        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.9f), 100);
        const auto gains = rig.render(kSamplesPerQuarter * 2, s, true, 512, &midi);

        expectNear(gains[99], 1.0, 1e-6, "idle before the note");
        expect(gains[100] < 0.98f, "begins ducking on the note sample");
        expectNear(gains[196], rig.curve.evaluate(96.0f / kSamplesPerQuarter), 0.02, "follows duck curve within 2 ms of the note sample");
        expectNear(gains[static_cast<size_t>(100 + kSamplesPerQuarter + 120)], 1.0, 1e-3, "idle after one cycle");
    });

    run("engine: audio transient restarts the curve", []
    {
        EngineRig rig(DuckCurve::fromShape(shapeIndex("Classic Pump")));
        auto s = dryTestSettings();
        s.mode = NDuck::params::TriggerMode::audio;
        s.thresholdDb = -20.0f;

        constexpr int hit = 3000;
        const auto gains = rig.render(kSamplesPerQuarter, s, false, 512, nullptr, [] (juce::AudioBuffer<float>& sc, int start)
        {
            for (int i = 0; i < sc.getNumSamples(); ++i)
            {
                const int n = start + i;
                if (n >= hit && n < hit + 200)
                    sc.setSample(0, i, 0.8f);
                else if (n < hit)
                    sc.setSample(0, i, 0.01f); // -40 dB noise floor stays below threshold
            }
        });

        expectNear(gains[hit - 1], 1.0, 1e-6, "idle before the transient");
        expect(gains[hit] < 0.98f, "begins ducking on the transient sample");
        expectNear(gains[hit + 96], rig.curve.evaluate(96.0f / kSamplesPerQuarter), 0.02, "follows duck curve within 2 ms of the transient sample");
        expect(gains[hit + 2000] > gains[hit + 96] && gains[hit + 2000] < 1.0f, "recovering after the transient");
    });

    //==============================================================================
    // Tools added in v0.2: trance gate, bands, phase rotate, bass mono, phase match, hold.

    struct StereoRender
    {
        std::vector<float> left, right;
        NDuck::DuckAnalysis::PhaseStats stats;
    };

    using Gen = std::function<float(int)>;
    const auto renderStereo = [] (DuckEngine& engine, const DuckEngine::Settings& s, int numSamples,
                                  const Gen& left, const Gen& right, const Gen& sidechain)
    {
        StereoRender result;
        constexpr int block = 256;

        for (int start = 0; start < numSamples; start += block)
        {
            const int n = juce::jmin(block, numSamples - start);
            juce::AudioBuffer<float> main(2, n), sc(1, n);
            for (int i = 0; i < n; ++i)
            {
                main.setSample(0, i, left(start + i));
                main.setSample(1, i, right(start + i));
                sc.setSample(0, i, sidechain ? sidechain(start + i) : 0.0f);
            }

            DuckEngine::Transport transport;
            transport.isPlaying = true;
            transport.hasPpq = true;
            transport.ppqPosition = static_cast<double>(start) / kSamplesPerQuarter;
            transport.bpm = kBpm;

            juce::MidiBuffer midi;
            engine.process(main, sidechain ? &sc : nullptr, midi, s, transport);

            for (int i = 0; i < n; ++i)
            {
                result.left.push_back(main.getSample(0, i));
                result.right.push_back(main.getSample(1, i));
            }
        }

        result.stats = engine.getAnalysis().getPhaseStats();
        return result;
    };

    const auto sine = [] (double hz, double phaseRad = 0.0, float amp = 0.5f)
    {
        return Gen([hz, phaseRad, amp] (int n)
        {
            return amp * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hz * n / kSampleRate + phaseRad));
        });
    };

    const auto rms = [] (const std::vector<float>& v, size_t from)
    {
        double sum = 0.0;
        for (size_t i = from; i < v.size(); ++i)
            sum += static_cast<double>(v[i]) * v[i];
        return std::sqrt(sum / static_cast<double>(juce::jmax<size_t>(1, v.size() - from)));
    };

    const auto prepared = [] (const DuckCurve::Lut& lut)
    {
        auto engine = std::make_unique<DuckEngine>();
        engine->prepare(kSampleRate);
        engine->setLut(lut);
        return engine;
    };

    DuckCurve::Lut openLut, closedLut;
    DuckCurve({ { 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } }).renderLut(openLut);
    DuckCurve({ { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } }).renderLut(closedLut);

    run("phase rotate: 180 degrees inverts, 90 degrees is orthogonal (60 Hz, 100 Hz, 5 kHz)", [&]
    {
        for (const double hz : { 60.0, 100.0, 5000.0 })
        {
            const auto renderAt = [&] (float degrees)
            {
                auto engine = prepared(openLut);
                DuckEngine::Settings s = dryTestSettings();
                s.rotateOn = true;
                s.rotateDeg = degrees;
                return renderStereo(*engine, s, 24000, sine(hz), sine(hz), {}).left;
            };

            const auto r0 = renderAt(0.0f), r90 = renderAt(90.0f), r180 = renderAt(180.0f);
            constexpr size_t from = 4800; // skip ramp + allpass settling; 19200 samples = whole periods
            double maxSum = 0.0, dot = 0.0, energy = 0.0;
            for (size_t i = from; i < r0.size(); ++i)
            {
                maxSum = juce::jmax(maxSum, static_cast<double>(std::abs(r0[i] + r180[i])));
                dot += static_cast<double>(r0[i]) * r90[i];
                energy += static_cast<double>(r0[i]) * r0[i];
            }

            const auto tag = " at " + juce::String(hz) + " Hz";
            expectNear(rms(r0, from), 0.5 / std::sqrt(2.0), 0.01, "rotation keeps the level" + tag);
            expect(maxSum < 1e-3, "0 and 180 degrees cancel" + tag);
            // |dot| = sin(phase error); 0.035 ~ 2 degrees
            expect(std::abs(dot / energy) < 0.035, "0 and 90 degrees are orthogonal" + tag + ", normalised dot " + juce::String(dot / energy));
        }
    });

    run("bass mono: removes low side, keeps high side", [&]
    {
        DuckEngine::Settings s = dryTestSettings();
        s.bassMono = true;
        s.bassMonoFreq = 120.0f;

        auto lowEngine = prepared(openLut);
        const auto low = renderStereo(*lowEngine, s, 24000, sine(30.0), sine(30.0, juce::MathConstants<double>::pi), {});
        auto highEngine = prepared(openLut);
        const auto high = renderStereo(*highEngine, s, 24000, sine(2000.0), sine(2000.0, juce::MathConstants<double>::pi), {});

        const double input = 0.5 / std::sqrt(2.0);
        expect(rms(low.left, 9600) < input * 0.1, "30 Hz side signal is folded to mono (cancelled), rms " + juce::String(rms(low.left, 9600)));
        expectNear(rms(high.left, 9600), input, input * 0.05, "2 kHz side signal is kept");
    });

    run("phase match: finds the rotation that aligns track and kick", [&]
    {
        DuckEngine::Settings s = dryTestSettings();
        auto inverted = prepared(openLut);
        const auto inv = renderStereo(*inverted, s, 48000 * 4, sine(60.0, juce::MathConstants<double>::pi), sine(60.0, juce::MathConstants<double>::pi), sine(60.0));
        expect(inv.stats.sidechainPresent, "sidechain detected");
        expectNear(inv.stats.originalCorrelation, -1.0, 0.05, "out-of-phase bass correlates -1 with the kick");
        expectNear(inv.stats.bestCorrelation, 1.0, 0.05, "rotation can bring it to +1");

        // Apply the suggested angle and check the low-band correlation of the result.
        DuckEngine::Settings fixed = s;
        fixed.rotateOn = true;
        fixed.rotateDeg = inv.stats.bestAngleDeg;
        auto check = prepared(openLut);
        const auto after = renderStereo(*check, fixed, 48000 * 4, sine(60.0, juce::MathConstants<double>::pi), sine(60.0, juce::MathConstants<double>::pi), sine(60.0));
        expect(after.stats.correlation > 0.9f, "after Phase Match the track correlates positively, got " + juce::String(after.stats.correlation));
    });

    run("phase match: accounts for the phase shift of Bass Mono", [&]
    {
        // Track and kick are in phase at the input, but the 150 Hz Bass Mono allpass shifts the
        // 60 Hz bass on its way out. Phase Match must undo that shift.
        DuckEngine::Settings s = dryTestSettings();
        s.bassMono = true;
        s.bassMonoFreq = 150.0f;

        auto measure = prepared(openLut);
        const auto before = renderStereo(*measure, s, 48000 * 4, sine(60.0), sine(60.0), sine(60.0));
        expect(before.stats.correlation < 0.5f, "the chain really shifts the bass (corr before " + juce::String(before.stats.correlation) + ")");

        DuckEngine::Settings fixed = s;
        fixed.rotateOn = true;
        fixed.rotateDeg = before.stats.bestAngleDeg;
        auto check = prepared(openLut);
        const auto after = renderStereo(*check, fixed, 48000 * 4, sine(60.0), sine(60.0), sine(60.0));
        expect(after.stats.correlation > 0.95f, "after Phase Match the output is in phase with the kick, got " + juce::String(after.stats.correlation)
                                                 + " at " + juce::String(before.stats.bestAngleDeg) + " deg");
    });

    run("phase match session: listens only while the kick plays, custom frequency", [&]
    {
        // Kick: 80 Hz bursts (100 ms on, 400 ms off). Bass: 80 Hz, 120 degrees late, plus a loud
        // 300 Hz tone that must be ignored with Match below 150 Hz.
        const Gen kick = [] (int n) { return (n % 24000) < 4800 ? 0.8f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 80.0 * n / kSampleRate)) : 0.0f; };
        const Gen bass = [] (int n)
        {
            const double t = n / kSampleRate;
            return static_cast<float>(0.4 * std::sin(juce::MathConstants<double>::twoPi * 80.0 * t - juce::degreesToRadians(120.0))
                                      + 0.4 * std::sin(juce::MathConstants<double>::twoPi * 300.0 * t));
        };

        DuckEngine::Settings s = dryTestSettings();
        s.matchFreq = 150.0f;
        auto engine = prepared(openLut);
        renderStereo(*engine, s, 48000, bass, bass, kick); // warm up
        engine->getAnalysis().requestPhaseMatch(1.0);
        expect(engine->getAnalysis().getMatchState() == NDuck::DuckAnalysis::MatchState::listening, "listening after the request");
        renderStereo(*engine, s, 48000 * 8, bass, bass, kick);
        expect(engine->getAnalysis().getMatchState() == NDuck::DuckAnalysis::MatchState::done, "session finishes once enough kick was heard");
        const auto result = engine->getAnalysis().takeMatchResult();

        DuckEngine::Settings fixed = s;
        fixed.rotateOn = true;
        fixed.rotateDeg = result.angleDeg;
        auto check = prepared(openLut);
        const auto after = renderStereo(*check, fixed, 48000 * 4, [] (int n) { return static_cast<float>(0.4 * std::sin(juce::MathConstants<double>::twoPi * 80.0 * n / kSampleRate - juce::degreesToRadians(120.0))); },
                                        [] (int n) { return static_cast<float>(0.4 * std::sin(juce::MathConstants<double>::twoPi * 80.0 * n / kSampleRate - juce::degreesToRadians(120.0))); },
                                        [] (int n) { return 0.8f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 80.0 * n / kSampleRate)); });
        expect(result.bestCorrelation > 0.9f, "kick-gated, low-passed correlation is high, got " + juce::String(result.bestCorrelation));
        expect(after.stats.correlation > 0.95f, "the found angle puts the 80 Hz bass in phase with the kick, got " + juce::String(after.stats.correlation)
                                                 + " at " + juce::String(result.angleDeg) + " deg");

        auto silent = prepared(openLut);
        silent->getAnalysis().requestPhaseMatch(1.0);
        renderStereo(*silent, s, 48000 * 10, bass, bass, [] (int) { return 0.0f; });
        expect(silent->getAnalysis().getMatchState() == NDuck::DuckAnalysis::MatchState::failed, "no kick -> the session fails instead of guessing");
    });

    run("sidechain: hold blocks retriggers, listen outputs the filtered sidechain", [&]
    {
        DuckEngine::Settings s = dryTestSettings();
        s.mode = NDuck::params::TriggerMode::audio;
        s.thresholdDb = -20.0f;
        s.holdMs = 200.0f;

        // Two hits 100 ms apart: the second must be ignored with 200 ms hold.
        const Gen hits = [] (int n) { return ((n >= 1000 && n < 1100) || (n >= 5800 && n < 5900)) ? 0.8f : 0.0f; };
        auto engine = prepared([] { DuckCurve::Lut l; DuckCurve::fromShape(0).renderLut(l); return l; }());
        const auto out = renderStereo(*engine, s, 12000, [] (int) { return 1.0f; }, [] (int) { return 1.0f; }, hits);
        expect(out.left[1000] < 0.98f && out.left[1096] < 0.05f, "first hit triggers");
        expect(out.left[5896] > 0.05f, "second hit inside hold does not restart the curve");

        DuckEngine::Settings listen = dryTestSettings();
        listen.scListen = true;
        auto listenEngine = prepared(openLut);
        const auto heard = renderStereo(*listenEngine, listen, 4800, [] (int) { return 0.0f; }, [] (int) { return 0.0f; }, sine(440.0));
        expectNear(rms(heard.left, 2400), 0.5 / std::sqrt(2.0), 0.01, "listen outputs the sidechain");
    });

    run("audio lookahead: PDC reported and ducking precedes transient", [&]
    {
        auto engine = prepared([] { DuckCurve::Lut l; DuckCurve::fromShape(0).renderLut(l); return l; }());
        DuckEngine::Settings s = dryTestSettings();
        s.mode = NDuck::params::TriggerMode::audio;
        s.thresholdDb = -20.0f;
        s.lookaheadMs = 5.0f; // 240 samples at 48 kHz

        constexpr int hit = 3000;
        const Gen pulse = [] (int n) { return (n >= hit && n < hit + 100) ? 0.9f : 0.0f; };
        const Gen stepMain = [] (int n) { return n >= hit ? 1.0f : 0.5f; };
        const auto out = renderStereo(*engine, s, 8000, stepMain, stepMain, pulse);

        expect(engine->getLatencySamples() == 240, "5 ms lookahead at 48 kHz reports 240 samples PDC, got " + juce::String(engine->getLatencySamples()));
        // Before hit, delayed main is 0.5 and unducked.
        expectNear(out.left[hit - 10], 0.5, 1e-3, "unducked before transient");
        // At sample hit, detector fires immediately -> delayed main is ducked 240 samples BEFORE stepMain's jump arrives at hit+240!
        expect(out.left[hit] < 0.49f && out.left[hit + 96] < 0.02f, "ducking starts on detector hit, 5 ms ahead of delayed main");

        // Switching back to SYNC must report 0 latency.
        DuckEngine::Settings syncS = s;
        syncS.mode = NDuck::params::TriggerMode::sync;
        renderStereo(*engine, syncS, 1024, stepMain, stepMain, {});
        expect(engine->getLatencySamples() == 0, "SYNC mode reports 0 samples PDC");
    });

    run("2-band split: ducks low band while preserving high band", [&]
    {
        DuckEngine::Settings s = dryTestSettings();
        s.splitMode = true;
        s.splitFreq = 200.0f;
        s.depth = 1.0f;
        s.highDepth = 0.0f;

        auto lowEng = prepared(closedLut);
        const auto lowOut = renderStereo(*lowEng, s, 24000, sine(50.0), sine(50.0), {});
        auto highEng = prepared(closedLut);
        const auto highOut = renderStereo(*highEng, s, 24000, sine(3000.0), sine(3000.0), {});

        const double inRms = 0.5 / std::sqrt(2.0);
        expect(rms(lowOut.left, 9600) < inRms * 0.05, "50 Hz low band is heavily ducked, rms " + juce::String(rms(lowOut.left, 9600)));
        expectNear(rms(highOut.left, 9600), inRms, inRms * 0.05, "3 kHz high band is untouched with highDepth=0%");

        s.highDepth = 0.5f;
        auto highHalfEng = prepared(closedLut);
        const auto highHalfOut = renderStereo(*highHalfEng, s, 24000, sine(3000.0), sine(3000.0), {});
        expectNear(rms(highHalfOut.left, 9600), inRms * 0.5, inRms * 0.05, "3 kHz high band ducks 50% with highDepth=50%");
    });

    run("channel target: MID and SIDE duck independently", [&]
    {
        const double inRms = 0.5 / std::sqrt(2.0);
        const auto negSine = [&] (double hz) { return sine(hz, juce::MathConstants<double>::pi); };

        // MID mode: pure Mid ducks to 0, pure Side passes untouched.
        {
            DuckEngine::Settings s = dryTestSettings();
            s.channelMode = NDuck::params::ChannelMode::mid;
            auto midEng = prepared(closedLut);
            const auto midOut = renderStereo(*midEng, s, 12000, sine(200.0), sine(200.0), {});
            auto sideEng = prepared(closedLut);
            const auto sideOut = renderStereo(*sideEng, s, 12000, sine(200.0), negSine(200.0), {});

            expect(rms(midOut.left, 4800) < 1e-4, "MID mode ducks pure Mid to silence");
            expectNear(rms(sideOut.left, 4800), inRms, inRms * 0.02, "MID mode leaves pure Side untouched");
        }

        // SIDE mode: pure Side ducks to 0, pure Mid passes untouched.
        {
            DuckEngine::Settings s = dryTestSettings();
            s.channelMode = NDuck::params::ChannelMode::side;
            auto midEng = prepared(closedLut);
            const auto midOut = renderStereo(*midEng, s, 12000, sine(200.0), sine(200.0), {});
            auto sideEng = prepared(closedLut);
            const auto sideOut = renderStereo(*sideEng, s, 12000, sine(200.0), negSine(200.0), {});

            expectNear(rms(midOut.left, 4800), inRms, inRms * 0.02, "SIDE mode leaves pure Mid untouched");
            expect(rms(sideOut.left, 4800) < 1e-4, "SIDE mode ducks pure Side to silence");
        }
    });

    run("delta audition: nulls when unducked and isolates carved-out audio (with lookahead)", [&]
    {
        const double inRms = 0.5 / std::sqrt(2.0);

        // Unducked (depth=0) in AUDIO mode with 5 ms lookahead must null cleanly!
        {
            DuckEngine::Settings s = dryTestSettings();
            s.mode = NDuck::params::TriggerMode::audio;
            s.lookaheadMs = 5.0f;
            s.depth = 0.0f;
            s.delta = true;
            auto eng = prepared(closedLut);
            const auto out = renderStereo(*eng, s, 12000, sine(220.0), sine(220.0), {});
            expect(rms(out.left, 4800) < 1e-5, "DELTA nulls cleanly with depth=0 and 5 ms lookahead, rms " + juce::String(rms(out.left, 4800)));
        }

        // Fully ducked (closedLut, depth=1) in DELTA outputs the carved-out signal.
        {
            DuckEngine::Settings s = dryTestSettings();
            s.depth = 1.0f;
            s.delta = true;
            auto eng = prepared(closedLut);
            const auto out = renderStereo(*eng, s, 12000, sine(220.0), sine(220.0), {});
            expectNear(rms(out.left, 4800), inRms, inRms * 0.02, "DELTA outputs full carved-out signal at 100% duck");
        }

        // Split mode + DELTA: untouched high band nulls, ducked low band is audible.
        {
            DuckEngine::Settings s = dryTestSettings();
            s.splitMode = true;
            s.splitFreq = 200.0f;
            s.depth = 1.0f;
            s.highDepth = 0.0f;
            s.delta = true;
            auto lowEng = prepared(closedLut);
            const auto lowOut = renderStereo(*lowEng, s, 24000, sine(50.0), sine(50.0), {});
            auto highEng = prepared(closedLut);
            const auto highOut = renderStereo(*highEng, s, 24000, sine(3000.0), sine(3000.0), {});
            expectNear(rms(lowOut.left, 9600), inRms, inRms * 0.05, "SPLIT DELTA isolates carved-out 50 Hz low band");
            expect(rms(highOut.left, 9600) < inRms * 0.05, "SPLIT DELTA nulls untouched 3 kHz high band");
        }
    });

    run("hilbert: 64-bit multi-SR quadrature accuracy (44.1..192 kHz, 25 Hz..10 kHz)", [&]
    {
        for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            for (const double hz : { 25.0, 60.0, 1000.0, 10000.0 })
            {
                NDuck::dsp::HilbertPair hp;
                hp.prepare(sr);
                const int settle = static_cast<int>(sr * 0.25);
                const int measure = static_cast<int>(sr * 1.0); // integer cycles for 25, 60, 1000, 10000 Hz
                double dot = 0.0, eRe = 0.0, eIm = 0.0;
                for (int n = 0; n < settle + measure; ++n)
                {
                    const double x = std::sin(juce::MathConstants<double>::twoPi * hz * n / sr);
                    double re = 0.0, im = 0.0;
                    hp.process(x, re, im);
                    if (n >= settle)
                    {
                        dot += re * im;
                        eRe += re * re;
                        eIm += im * im;
                    }
                }
                const double normDot = std::abs(dot) / std::sqrt(juce::jmax(1e-18, eRe * eIm));
                const double levelRatio = std::sqrt(eRe / juce::jmax(1e-18, eIm));
                const auto tag = " sr=" + juce::String(sr, 0) + " hz=" + juce::String(hz, 0);
                expect(normDot < 0.025, "quadrature orthogonal" + tag + " |dot|=" + juce::String(normDot, 4));
                expectNear(levelRatio, 1.0, 0.01, "unity allpass magnitude" + tag);
            }
        }
    });

    run("3-band split: independent Low/Mid/High curves and phase-coherent DELTA", [&]
    {
        const double inRms = 0.5 / std::sqrt(2.0);
        DuckEngine::Settings s = dryTestSettings();
        s.threeBandMode = true;
        s.useBandCurves = true;
        s.splitFreq = 200.0f;
        s.splitHighFreq = 2500.0f;
        s.depth = 1.0f;
        s.midDepth = 1.0f;
        s.highDepth = 1.0f;

        auto makeThreeBandEngine = [&]
        {
            auto eng = prepared(openLut);
            eng->setBandLut(0, closedLut); // Low fully ducked
            eng->setBandLut(1, openLut);   // Mid untouched
            DuckCurve::Lut halfLut;
            halfLut.fill(0.5f);
            eng->setBandLut(2, halfLut);   // High 50% ducked
            return eng;
        };

        auto lowEng = makeThreeBandEngine();
        const auto lowOut = renderStereo(*lowEng, s, 24000, sine(50.0), sine(50.0), {});
        auto midEng = makeThreeBandEngine();
        const auto midOut = renderStereo(*midEng, s, 24000, sine(800.0), sine(800.0), {});
        auto hiEng = makeThreeBandEngine();
        const auto hiOut = renderStereo(*hiEng, s, 24000, sine(6000.0), sine(6000.0), {});

        expect(rms(lowOut.left, 9600) < inRms * 0.05, "3-band Low (50 Hz) follows closed band curve");
        expectNear(rms(midOut.left, 9600), inRms, inRms * 0.06, "3-band Mid (800 Hz) follows open band curve");
        expectNear(rms(hiOut.left, 9600), inRms * 0.5, inRms * 0.06, "3-band High (6 kHz) follows 50% band curve");

        // DELTA mode: untouched Mid must null cleanly while ducked Low outputs full carved signal
        s.delta = true;
        auto deltaMidEng = makeThreeBandEngine();
        const auto deltaMidOut = renderStereo(*deltaMidEng, s, 24000, sine(800.0), sine(800.0), {});
        expect(rms(deltaMidOut.left, 9600) < inRms * 0.05, "3-band DELTA nulls untouched Mid band");
    });

    run("MIDI curve banks: key-switching C1/C#1 switches active pattern bank lock-free", [&]
    {
        auto engine = prepared(closedLut);
        engine->setBankLut(0, closedLut);
        engine->setBankLut(1, openLut);

        DuckEngine::Settings s = dryTestSettings();
        s.midiBankSwitch = true;
        s.curveBank = 0;

        juce::AudioBuffer<float> buf(2, 1024);
        juce::MidiBuffer midi;
        DuckEngine::Transport tr;
        tr.isPlaying = true;
        tr.hasPpq = true;
        tr.bpm = kBpm;

        // Block 1: bank 0 (closed) -> output near 0
        for (int ch = 0; ch < 2; ++ch)
            juce::FloatVectorOperations::fill(buf.getWritePointer(ch), 1.0f, 1024);
        engine->process(buf, nullptr, midi, s, tr);
        expect(buf.getSample(0, 900) < 0.05f, "bank 0 starts closed");

        // Block 2: send MIDI Note 37 (C#1 -> bank 1 = open) at sample 0
        midi.addEvent(juce::MidiMessage::noteOn(1, DuckEngine::kMidiBankBaseNote + 1, 1.0f), 0);
        for (int ch = 0; ch < 2; ++ch)
            juce::FloatVectorOperations::fill(buf.getWritePointer(ch), 1.0f, 1024);
        tr.ppqPosition += 1024.0 / static_cast<double>(kSamplesPerQuarter);
        engine->process(buf, nullptr, midi, s, tr);
        expect(engine->getActiveBank() == 1 && buf.getSample(0, 900) > 0.95f, "MIDI note 37 switches lock-free to open bank 1");
    });

    run("MIDI lookahead: reports PDC and cubic lookahead ducks ahead of transient", [&]
    {
        auto engine = prepared([] { DuckCurve::Lut l; DuckCurve::fromShape(0).renderLut(l); return l; }());
        DuckEngine::Settings s = dryTestSettings();
        s.mode = NDuck::params::TriggerMode::midi;
        s.lookaheadMs = 5.0f; // 240 samples @ 48 kHz

        juce::AudioBuffer<float> buf(2, 1024);
        for (int ch = 0; ch < 2; ++ch)
            juce::FloatVectorOperations::fill(buf.getWritePointer(ch), 1.0f, 1024);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 400);

        DuckEngine::Transport tr;
        engine->process(buf, nullptr, midi, s, tr);
        expect(engine->getLatencySamples() == 240, "MIDI mode 5 ms lookahead reports 240 samples PDC");
        expect(buf.getSample(0, 350) > 0.95f && buf.getSample(0, 500) < 0.05f, "MIDI trigger ducks cleanly with cubic lookahead");
    });

    run("performance: all tools on, 48 kHz stereo", [&]
    {
        DuckEngine::Settings s = dryTestSettings();
        s.mode = NDuck::params::TriggerMode::audio;
        s.scFilter = NDuck::params::ScFilterType::lowPass;
        s.rotateOn = true;
        s.rotateDeg = 45.0f;
        s.bassMono = true;

        auto engine = prepared(openLut);
        constexpr int seconds = 20;
        const auto start = juce::Time::getMillisecondCounterHiRes();
        renderStereo(*engine, s, static_cast<int>(kSampleRate) * seconds, sine(55.0), sine(57.0), sine(50.0));
        const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - start;
        const double cpuPercent = elapsedMs / (seconds * 1000.0) * 100.0;
        std::printf("  info: %.2f %% of one core (render includes test buffer copies)\n", cpuPercent);
        expect(cpuPercent < 5.0, "uses less than 5 % of a core");
    });

    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

#pragma once

#include <fstream>
#include <iostream>
#include "NBundleTube.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace nbundle::test
{
// Fixed stereo stimulus, including isolated peaks and a short release tail.
// Compare the resulting channel blocks across builds on the same machine.
template <typename Processor>
int renderLegacy(const char* path, int first, int count)
{
    std::ofstream out(path, std::ios::binary);
    juce::AudioBuffer<float> buffer(2, 257);
    juce::MidiBuffer midi;
    for (int program = first; program < first + count; ++program)
    {
        Processor processor;
        processor.setCurrentProgram(program);
        processor.prepareToPlay(48000.0, 128);
        for (int block = 0; block < 96; ++block)
        {
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                const int n = block * buffer.getNumSamples() + i;
                const double t = n * juce::MathConstants<double>::twoPi / 48000.0;
                const double bass = 0.37 * std::sin(73 * t);
                const double scale = block < 65 ? 1.0 : 0.09;
                buffer.setSample(0, i, float(scale * (bass + 0.17 * std::sin(1333 * t) + (n % 2801 == 0 ? 0.48 : 0.0))));
                buffer.setSample(1, i, float(scale * (bass + 0.15 * std::sin(8093 * t))));
            }
            processor.processBlock(buffer, midi);
            for (int ch = 0; ch < 2; ++ch)
                out.write(reinterpret_cast<const char*>(buffer.getReadPointer(ch)), buffer.getNumSamples() * sizeof(float));
        }
    }
    out.close();
    return out ? 0 : 1;
}

struct Probe
{
    double rms = 0, dc = 0;
    std::array<double, 3> amplitude {};
    bool finite = true;
    double harmonicDb(int h) const { return dsp::linToDb(amplitude[size_t(h - 1)] / std::max(1.e-12, amplitude[0])); }
};

// Exercise the complete host-facing processor, including oversampling, routing,
// post-trim and state. 500 Hz is coherent and inside the default LMF band.
template <typename Processor>
Probe measure(Processor& p, int hz = 500, bool side = false)
{
    p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 480);
    juce::MidiBuffer midi;
    Probe result;
    std::array<double, 3> re {}, im {};
    for (int block = 0; block < 64; ++block)
    {
        for (int i = 0; i < 480; ++i)
        {
            const float x = float(0.4 * std::sin(dsp::kTwoPi * hz * (480 * block + i) / 48000.0));
            audio.setSample(0, i, x);
            audio.setSample(1, i, side ? -x : x);
        }
        p.processBlock(audio, midi);
        for (int i = 0; i < 480; ++i)
        {
            const double x = audio.getSample(0, i);
            result.finite &= std::isfinite(x) && std::isfinite(audio.getSample(1, i));
            if (block < 54) continue;
            result.dc += x / 4800;
            result.rms += x * x / 4800;
            for (int h = 1; h <= 3; ++h)
            {
                const double phase = dsp::kTwoPi * hz * h * (480 * block + i) / 48000.0;
                re[size_t(h - 1)] += x * std::cos(phase);
                im[size_t(h - 1)] += x * std::sin(phase);
            }
        }
    }
    result.rms = std::sqrt(result.rms);
    for (size_t i = 0; i < 3; ++i) result.amplitude[i] = std::hypot(re[i], im[i]) / 2400;
    return result;
}

template <typename Processor, typename Initialise, typename Meter>
bool testTube(const tube::Ids& ids, int muMode, Initialise initialise, Meter gr)
{
    Processor p;
    auto& state = p.getState();
    auto set = [&](const char* id, float value) { dsp::setParamPlain(state, id, value); };
    initialise(p);
    set(ids.mode, tube::line);
    set(ids.drive, 55);
    set(ids.inputIron, 0);
    set(ids.outputIron, 0);
    set(ids.balance, -100);
    const auto even = measure(p);
    const double lineGr = gr(p);
    set(ids.balance, 100);
    const auto odd = measure(p);
    set(ids.mode, float(muMode));
    set(ids.headroom, -6);
    const auto hot = measure(p);
    const double muGr = gr(p);
    set(ids.headroom, 9);
    const auto cool = measure(p);
    const double difference = std::abs(gr(p) - muGr);
    const bool harmonics = even.finite && odd.finite && hot.finite && cool.finite
        && even.harmonicDb(2) > even.harmonicDb(3) + 6
        && odd.harmonicDb(3) > odd.harmonicDb(2) + 12
        && odd.harmonicDb(3) > even.harmonicDb(3) + 6
        && std::abs(even.dc) < 0.0001 && std::abs(odd.dc) < 0.0001;
    const bool dynamics = lineGr < 0.001 && muGr > 2.0 && difference < 0.01
        && hot.harmonicDb(3) > cool.harmonicDb(3) + 6;
    std::cout << (harmonics ? "[PASS]" : "[FAIL]") << " Tube H2/H3 (dBr) at H2 end "
              << even.harmonicDb(2) << "/" << even.harmonicDb(3) << ", H3 end "
              << odd.harmonicDb(2) << "/" << odd.harmonicDb(3) << ", DC " << even.dc << "\n";
    std::cout << (dynamics ? "[PASS]" : "[FAIL]") << " Line GR " << lineGr << ", MU GR " << muGr
              << " dB, headroom GR change " << difference << " dB, H3 hot/cool "
              << hot.harmonicDb(3) << "/" << cool.harmonicDb(3) << " dBr\n";

    set(ids.voice, tube::vintage);
    set(ids.inputIron, 41);
    set(ids.outputIron, 63);
    if (ids.nfb) set(ids.nfb, 1);
    if (ids.tran) set(ids.tran, -45);
    if (ids.tone) set(ids.tone, 3.5f);
    if (ids.freq) set(ids.freq, 2400);
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    initialise(p);
    const bool cleared = dsp::loadInt(state, ids.mode) == tube::off;
    p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    const bool recall = cleared && dsp::loadInt(state, ids.mode) == muMode
        && dsp::loadInt(state, ids.voice) == tube::vintage
        && std::abs(dsp::loadFloat(state, ids.drive) - 55) < 0.01
        && std::abs(dsp::loadFloat(state, ids.headroom) - 9) < 0.01
        && std::abs(dsp::loadFloat(state, ids.balance) - 100) < 0.01
        && std::abs(dsp::loadFloat(state, ids.inputIron) - 41) < 0.01
        && std::abs(dsp::loadFloat(state, ids.outputIron) - 63) < 0.01
        && (!ids.nfb || dsp::loadInt(state, ids.nfb) == 1)
        && (!ids.tran || std::abs(dsp::loadFloat(state, ids.tran) + 45) < 0.01)
        && (!ids.tone || std::abs(dsp::loadFloat(state, ids.tone) - 3.5f) < 0.01)
        && (!ids.freq || std::abs(dsp::loadFloat(state, ids.freq) - 2400) < 1.0f);
    if (ids.nfb) set(ids.nfb, 0);
    if (ids.tran) set(ids.tran, 0);
    if (ids.tone) set(ids.tone, 0);
    if (ids.freq) set(ids.freq, 1800);
    std::cout << (recall ? "[PASS]" : "[FAIL]") << " Tube factory reset and host state recall\n";

    bool stable = true;
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        p.prepareToPlay(rate, 64);
        juce::AudioBuffer<float> audio(2, 251);
        juce::MidiBuffer midi;
        for (int b = 0; b < 72; ++b)
        {
            set(ids.mode, float((b / 7) % (muMode == tube::variMu ? 4 : 3)));
            set(ids.voice, float((b / 5) % 3));
            set(ids.headroom, (b & 1) ? -12 : 12);
            set(ids.drive, (b & 2) ? 0 : 100);
            if (ids.nfb) set(ids.nfb, (b & 4) ? 1 : 0);
            if (ids.tran) set(ids.tran, (b & 1) ? -100.0f : 100.0f);
            if (ids.tone) set(ids.tone, (b & 2) ? -6.0f : 6.0f);
            if (ids.freq) set(ids.freq, (b & 4) ? 240.0f : 6800.0f);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 251; ++i)
                    audio.setSample(ch, i, float(0.5 * std::sin((b * 251 + i) * 0.04 + ch)));
            p.processBlock(audio, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 251; ++i)
                    stable &= std::isfinite(audio.getSample(ch, i)) && std::abs(audio.getSample(ch, i)) < 1.5f;
        }
    }
    std::cout << (stable ? "[PASS]" : "[FAIL]") << " Tube automation at 44.1/48/96 kHz, oversized blocks\n";
    // Native-rate stage in isolation, without relying on nComp oversampling.
    // A coherent 16.3 kHz probe folds H2 and H3 into 15.4 kHz and 900 Hz.
    tube::Stage stage;
    stage.prepare(48000);
    stage.set({ tube::line, tube::stock, 55, 0, 0, 0, 0 });
    std::array<double, 3> re {}, im {};
    for (int i = 0; i < 24000; ++i)
    {
        const double phase = dsp::kTwoPi * 16300.0 * i / 48000.0;
        stage.advance();
        const double y = stage.process(0.4 * std::sin(phase), 1, 0);
        if (i < 19200) continue;
        for (size_t h = 0; h < re.size(); ++h)
        {
            re[h] += y * std::cos((h + 1) * phase);
            im[h] += y * std::sin((h + 1) * phase);
        }
    }
    auto magnitude = [&](size_t h) { return std::hypot(re[h], im[h]); };
    const double fold = dsp::linToDb(std::max(magnitude(1), magnitude(2)) / magnitude(0));
    const bool hfOk = magnitude(0) > 100 && fold < -65;
    std::cout << (hfOk ? "[PASS]" : "[FAIL]") << " Tube 16.3 kHz folded H2/H3 peak " << fold << " dBr\n";
    // Exercise independent transformer controls and the input-level memory.
    auto body = [](int voicing, float inIron, float outIron)
    {
        tube::Stage probe;
        probe.prepare(48000);
        probe.set({ tube::line, voicing, 65, 0, -20, inIron, outIron });
        double energy = 0;
        for (int i = 0; i < 24000; ++i)
        {
            probe.advance();
            const double y = probe.process(0.5 * std::sin(dsp::kTwoPi * i / 600), 1, 0);
            if (i >= 19200) energy += y * y;
        }
        return std::sqrt(energy / 4800);
    };
    const double reference = body(tube::stock, 0, 0);
    const double ironIn = body(tube::stock, 100, 0);
    const double ironOut = body(tube::stock, 0, 100);
    const double old = body(tube::vintage, 0, 0);
    const double modern = body(tube::modern, 0, 0);
    const bool voiceOk = ironIn < reference - 0.001 && ironOut < reference - 0.001
        && std::abs(ironIn - ironOut) > 1.e-4 && old < reference && reference < modern;
    tube::Recovery memory;
    memory.prepare(48000);
    for (int i = 0; i < 480; ++i) memory.process(8, true);
    const double shortTail = memory.process(0, true);
    for (int i = 0; i < 48000; ++i) memory.process(8, true);
    const double longTail = memory.process(0, true);
    const bool recoveryOk = shortTail < 0.4 && longTail > 5.0 && memory.process(0, false) == 0;
    std::cout << (voiceOk && recoveryOk ? "[PASS]" : "[FAIL]") << " Tube voices, cores and recovery."
              << " Iron 80 Hz in/out " << dsp::linToDb(ironIn / reference) << "/"
              << dsp::linToDb(ironOut / reference) << " dB, short/long tail "
              << shortTail << "/" << longTail << " dB\n";

    // NFB (+5 dB open-loop drive + B+ rail sag), Tran (remote-cutoff curvature + transient snap),
    // and passive MEQ-A audio-path Tone/Freq shaping.
    bool nfbOk = true, tranOk = true, meqOk = true;
    if (ids.nfb)
    {
        initialise(p);
        set(ids.mode, tube::line);
        set(ids.voice, tube::vintage);
        set(ids.drive, 35);
        set(ids.headroom, 0);
        set(ids.balance, -30);
        set(ids.inputIron, 35);
        set(ids.outputIron, 30);
        set(ids.nfb, 0);
        const auto stockLoop = measure(p);
        set(ids.nfb, 1);
        const auto openLoop = measure(p);
        const double h2Lift = openLoop.harmonicDb(2) - stockLoop.harmonicDb(2);
        const double h3Lift = openLoop.harmonicDb(3) - stockLoop.harmonicDb(3);
        const double gainDrift = std::abs(dsp::linToDb(openLoop.rms / std::max(1.e-9, stockLoop.rms)));

        // B+ sag check: early onset vs settled rail under heavy open-loop drive.
        tube::Stage sagProbe;
        sagProbe.prepare(48000);
        sagProbe.set({ tube::line, tube::vintage, 65, 0, -25, 40, 35, 1 });
        double earlySq = 0, lateSq = 0;
        for (int i = 0; i < 14400; ++i)
        {
            sagProbe.advance();
            const double y = sagProbe.process(0.65 * std::sin(dsp::kTwoPi * 400.0 * i / 48000.0), 1, 0);
            if (i >= 120 && i < 600) earlySq += y * y / 480.0;
            if (i >= 12000) lateSq += y * y / 2400.0;
        }
        const double sagDb = dsp::linToDb(std::sqrt(earlySq) / std::max(1.e-9, std::sqrt(lateSq)));
        nfbOk = openLoop.finite && std::max(h2Lift, h3Lift) > 4.0 && gainDrift < 1.8
             && std::abs(openLoop.dc) < 0.0001 && sagDb > 0.12 && sagDb < 2.2;
        std::cout << (nfbOk ? "[PASS]" : "[FAIL]") << " Tube NFB open-loop drive: H2/H3 lift +"
                  << h2Lift << "/+" << h3Lift << " dB, trim drift " << gainDrift
                  << " dB, B+ sag " << sagDb << " dB\n";
    }

    if (ids.tran)
    {
        initialise(p);
        if (ids.nfb) set(ids.nfb, 0);
        if (ids.tone) set(ids.tone, 0);
        set(ids.mode, float(muMode));
        set(ids.drive, 30);
        set(ids.headroom, 0);
        set(ids.tran, -100);
        measure(p);
        const double grVelvet = gr(p);
        set(ids.tran, 0);
        measure(p);
        const double grCenter = gr(p);
        set(ids.tran, 100);
        measure(p);
        const double grSnap = gr(p);

        auto measureBurstCrest = [&](float tranVal)
        {
            initialise(p);
            set(ids.mode, float(muMode));
            set(ids.tran, tranVal);
            p.prepareToPlay(48000, 128);
            juce::AudioBuffer<float> buf(2, 128);
            juce::MidiBuffer midi;
            double bodySq = 0;
            int bodyCount = 0;
            for (int b = 0; b < 18; ++b)
            {
                for (int i = 0; i < 128; ++i)
                {
                    const int sampleIdx = b * 128 + i;
                    const float x = sampleIdx < 512 ? 0.0f : float(0.65 * std::sin(dsp::kTwoPi * 500.0 * sampleIdx / 48000.0));
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, x);
                }
                p.processBlock(buf, midi);
                for (int i = 0; i < 128; ++i)
                {
                    const int sampleIdx = b * 128 + i;
                    // Measure transient attack body (4..24 ms after burst onset)
                    if (sampleIdx >= 512 + 192 && sampleIdx < 512 + 1152)
                    {
                        const double y = buf.getSample(0, i);
                        bodySq += y * y;
                        ++bodyCount;
                    }
                }
            }
            return std::sqrt(bodySq / std::max(1, bodyCount));
        };
        const double peakVelvet = measureBurstCrest(-100);
        const double peakSnap = measureBurstCrest(100);
        tranOk = grVelvet > grCenter + 0.5 && grCenter > grSnap + 0.5 && peakSnap > peakVelvet * 1.04;
        std::cout << (tranOk ? "[PASS]" : "[FAIL]") << " Tube Tran remote-cutoff GR velvet/stock/snap "
                  << grVelvet << "/" << grCenter << "/" << grSnap << " dB, transient crest "
                  << dsp::linToDb(peakSnap / std::max(1.e-9, peakVelvet)) << " dB\n";
    }

    if (ids.tone && ids.freq)
    {
        initialise(p);
        set(ids.mode, tube::line);
        if (ids.nfb) set(ids.nfb, 0);
        if (ids.tran) set(ids.tran, 0);
        set(ids.drive, 0);
        set(ids.inputIron, 0);
        set(ids.outputIron, 0);
        set(ids.tone, 0);
        set(ids.freq, 2500);
        const auto flatLow = measure(p, 350);
        const auto flatHigh = measure(p, 2500);
        const double flatDelta = std::abs(dsp::linToDb(flatHigh.amplitude[0] / std::max(1.e-9, flatLow.amplitude[0])));

        set(ids.tone, 5.0f);
        set(ids.freq, 2500);
        const auto boostLow = measure(p, 350);
        const auto boostHigh = measure(p, 2500);
        const double boostTilt = dsp::linToDb(boostHigh.amplitude[0] / std::max(1.e-9, boostLow.amplitude[0]));

        set(ids.tone, -5.0f);
        set(ids.freq, 350);
        const auto cutLow = measure(p, 350);
        const auto cutHigh = measure(p, 2500);
        const double cutDip = dsp::linToDb(cutHigh.amplitude[0] / std::max(1.e-9, cutLow.amplitude[0]));

        // Verify MEQ sits post-detector and never alters Vari-Mu GR.
        set(ids.mode, float(muMode));
        set(ids.drive, 35);
        set(ids.freq, 500);
        set(ids.tone, -5.0f);
        measure(p, 500);
        const double grCut = gr(p);
        set(ids.tone, 5.0f);
        measure(p, 500);
        const double grBoost = gr(p);
        const double meqGrDrift = std::abs(grBoost - grCut);

        meqOk = flatDelta < 0.02 && boostTilt > 3.6 && boostTilt < 5.6
             && cutDip > 3.6 && cutDip < 5.6 && meqGrDrift < 0.05;
        std::cout << (meqOk ? "[PASS]" : "[FAIL]") << " Tube MEQ-A Tone: flat " << flatDelta
                  << " dB, +5dB@2.5k tilt +" << boostTilt << " dB, -5dB@350Hz dip -"
                  << cutDip << " dB, detector GR drift " << meqGrDrift << " dB\n";
        set(ids.tone, 0);
    }

    return harmonics && dynamics && recall && stable && hfOk && voiceOk && recoveryOk
        && nfbOk && tranOk && meqOk;
}
} // namespace nbundle::test

#pragma once

// Real plug-in instances with closed editors. Exercise the same command as the MASTER button.
template <typename Check>
void checkAutomaticMix(Check check)
{
    using namespace NMix;
    using namespace NMix::params;
    juce::MidiBuffer midi;
    auto get = [](NMixAudioProcessor& p, const char* param) { return nbundle::dsp::loadFloat(p.getState(), param, 0); };
    auto makeTrack = [](const char* name) {
        auto t = std::make_unique<NMixAudioProcessor>();
        t->setNonRealtime(true);
        t->setCustomTrackName(name);
        t->prepareToPlay(kSr, kBlock);
        return t;
    };
    auto master = makeTrack("Bus");
    setParam(*master, kInstanceRole, 1);
    auto& hub = master->getHub();
    hub.setGlobalPhaseLinear(false);
    auto tone = [&](NMixAudioProcessor& t, float hz, float amp, float right = 1.0f) {
        juce::AudioBuffer<float> b(2, kBlock);
        for (int block = 0; block < 64; ++block)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float x = amp * std::sin(juce::MathConstants<double>::twoPi * hz * (block * kBlock + i) / kSr);
                b.setSample(0, i, x);
                b.setSample(1, i, x * right);
            }
            t.processBlock(b, midi);
        }
        return rmsDb(b);
    };

    {
        auto bass = makeTrack("Bass");
        auto guitar = makeTrack("Lead Guitar");
        auto quiet = makeTrack("Pad");
        auto muted = makeTrack("Snare");
        auto off = makeTrack("FX");
        setParam(*muted, kMute, 1);
        setParam(*off, kPower, 0);
        setParam(*guitar, kGainDb, 4.0f);
        tone(*bass, 75, 0.04f);
        tone(*guitar, 2100, 0.65f);
        tone(*muted, 210, 0.22f);
        tone(*off, 700, 0.22f);
        hub.runAutoMix(GenreId::ModernPop, true, true);
        const auto stoppedGain = get(*guitar, kGainDb);
        juce::MemoryBlock saved;
        guitar->getStateInformation(saved);
        setParam(*guitar, kGainDb, 0.0f);
        guitar->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        const auto firstGain = get(*guitar, kGainDb);
        const auto firstBass = get(*bass, kGainDb);
        hub.runAutoMix(GenreId::ModernPop, true, true);
        const auto drift = std::max(std::abs(get(*guitar, kGainDb) - firstGain), std::abs(get(*bass, kGainDb) - firstBass));
        std::ostringstream s;
        s << "stopped=" << stoppedGain << " dB, applied=" << firstGain << " dB, drift=" << drift << " dB";
        check(19, "Closed track editors, stopped transport and repeatability",
              std::abs(stoppedGain - firstGain) < 0.05f && firstGain < -4 && drift < 0.05f, s.str());
        int changed = 0;
        for (auto* t : { quiet.get(), muted.get(), off.get() })
        {
            if (std::abs(get(*t, kDepth) - 20) > 0.01f || get(*t, kSculptAmount) > 0.1f) ++changed;
        }
        const auto role = static_cast<TrackRole>(guitar->getMySlot()->resolvedRole.load());
        check(20, "Skip silent, muted and powered-off tracks, preserve AUTO",
              changed == 0 && role == TrackRole::Guitar && get(*guitar, kTrackRole) == 0,
              "changed=" + std::to_string(changed) + ", lead guitar=" + trackRoleName(role));
        hub.resetAllFullTrackScans();
        auto before = get(*guitar, kGainDb);
        hub.runAutoMix(GenreId::HipHopTrap, true, true);
        check(21, "Reset discards stale output and prevents blind edits",
              std::abs(get(*guitar, kGainDb) - before) < 0.05f && guitar->getMySlot()->getScannedSeconds() == 0,
              hub.getMasterSummary().statusMessage.toStdString());
    }

    {
        auto wide = makeTrack("Stereo Pad");
        setParam(*wide, kDepth, 0);
        setParam(*wide, kSpaceOn, 0);
        setParam(*wide, kGainDb, -18);
        tone(*wide, 900, 0.35f, -1);
        const auto slot = wide->getMySlot();
        const auto peak = slot->fullTrueMaxPeak.load();
        const auto seconds = slot->getScannedSeconds();
        hub.runAutoMix(GenreId::TranceProg, true, true);
        std::ostringstream s;
        s << "input peak=" << peak << ", active=" << seconds << " s, width=" << get(*wide, kWidthPct);
        check(22, "Anti-phase stereo input, pre-fader peak and width protection",
              seconds > 0.60f && std::abs(peak - 0.35f) < 0.005f && get(*wide, kWidthPct) <= 100, s.str());
    }

    {
        auto t = makeTrack("Keys");
        for (auto param : { kSpaceOn, kWidthOn, kDepth, kEqOn, kAlignOn, kUnmaskAmount })
            setParam(*t, param, 0);
        setParam(*t, kCompRatio, 1);
        setParam(*t, kSatOn, 1);
        setParam(*t, kSatDrive, 20);
        setParam(*t, kClipperAmount, 42);
        const auto dip = tone(*t, 250, 0.03f) - 20 * std::log10(0.03 / std::sqrt(2.0));
        check(23, "Parallel clipper/exciter crossover transparency", std::abs(dip) < 1.0,
              "250 Hz level change=" + std::to_string(dip) + " dB");
    }
}

template <typename Check>
void checkSongDecisions(Check check)
{
    using namespace NMix;
    using namespace NMix::params;
    const auto genre = GenreId::ModernPop;
    auto master = std::make_unique<NMixAudioProcessor>();
    setParam(*master, kInstanceRole, 1);
    auto& hub = master->getHub();
    hub.setGlobalPhaseLinear(false);
    auto get = [](NMixAudioProcessor& t, const char* id) { return nbundle::dsp::loadFloat(t.getState(), id, 0); };
    auto guitarA = std::make_unique<NMixAudioProcessor>();
    auto guitarB = std::make_unique<NMixAudioProcessor>();
    guitarA->setCustomTrackName("Guitar A");
    guitarB->setCustomTrackName("Guitar B");
    for (auto* t : { guitarA.get(), guitarB.get() })
        t->prepareToPlay(kSr, kBlock);
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    auto play = [&](bool together, float hzA, float hzB)
    {
        hub.resetAllFullTrackScans();
        for (int b = 0; b < 200; ++b)
        {
            for (auto* track : { guitarA.get(), guitarB.get() })
            {
                const bool a = track == guitarA.get();
                const bool on = a || together ? b < 76 : b >= 120;
                for (int i = 0; i < kBlock; ++i)
                {
                    const float x = on ? 0.28 * std::sin(juce::MathConstants<double>::twoPi * (a ? hzA : hzB) * (b * kBlock + i) / kSr) : 0.0;
                    for (int c = 0; c < 2; ++c) buf.setSample(c, i, x);
                }
                track->processBlock(buf, midi);
            }
        }
    };
    play(false, 440, 460);
    hub.runAutoMix(genre, false, true);
    const float separate = get(*guitarA, kGainDb);
    const float pan = get(*guitarA, kPan);
    play(true, 440, 460);
    auto& undo = master->getUndoManager();
    hub.runAutoMix(genre, false, true, &undo);
    const float together = get(*guitarA, kGainDb);
    const float spread = get(*guitarB, kPan) - get(*guitarA, kPan);
    std::ostringstream d;
    d << "alternating=" << separate << " dB, stacked=" << together << " dB, pan spread=" << spread;
    check(25, "Same-role layers versus alternating parts", std::abs(pan) < 1 && spread > 65 && together < separate - 1, d.str());
    const bool restored = undo.undo() && std::abs(get(*guitarA, kGainDb) - separate) < 0.05f && std::abs(get(*guitarB, kPan)) < 1;
    hub.resetAllFullTrackScans();
    const bool redone = undo.redo() && std::abs(get(*guitarA, kGainDb) - together) < 0.05f && get(*guitarB, kPan) > 25;
    check(26, "Master undo and redo across tracks after resetting scan", restored && redone, "two tracks");

    juce::AudioBuffer<float> ref(2, 2048);
    ref.clear();
    const bool rejected = !hub.loadReferenceBufferSync(ref, 96000, "Silence");
    for (int i = 0; i < ref.getNumSamples(); ++i)
    {
        const float x = 0.3f * std::sin(juce::MathConstants<double>::twoPi * 1200 * i / 96000);
        ref.setSample(0, i, x);
        ref.setSample(1, i, -x);
    }
    const bool loaded = hub.loadReferenceBuffersSync({ &ref, &ref }, { 96000, 96000 }, "Pair");
    juce::MemoryBlock data;
    master->getStateInformation(data);
    hub.clearReference();
    master->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    const auto profile = hub.getReferenceProfile();
    check(27, "Short side-only references, silent rejection and project recall",
          loaded && rejected && profile.loaded && profile.trackCount == 2 && std::isfinite(profile.integratedLufs),
          "recalled=" + std::to_string(profile.trackCount));
    hub.clearReference();

    guitarA->setCustomTrackName("Bass");
    guitarB->setCustomTrackName("Vocal");
    play(true, 75, 1000);
    ref.setSize(2, 48000);
    auto referenceBalance = [&](float bass) {
        for (int i = 0; i < 48000; ++i)
        {
            const auto w = juce::MathConstants<double>::twoPi * i / 48000;
            const float x = bass * std::sin(w * 75) + 0.2 * std::sin(w * 1000);
            for (int c = 0; c < 2; ++c) ref.setSample(c, i, x);
        }
        hub.loadReferenceBufferSync(ref, kSr, "Target");
        hub.runAutoMix(genre, false, true);
        return get(*guitarA, kGainDb) - get(*guitarB, kGainDb);
    };
    const float lean = referenceBalance(0.05f);
    const float heavy = referenceBalance(0.65f);
    check(28, "Reference changes fader balance in the intended direction", heavy > lean + 2,
          "bass/vocal shift=" + std::to_string(heavy - lean) + " dB");
    hub.clearReference();

    for (double rate : { 44100.0, 96000.0 })
    {
        guitarA->prepareToPlay(rate, 127);
        juce::AudioBuffer<float> odd(2, 127);
        hub.resetAllFullTrackScans();
        for (int b = 0; b < 400; ++b)
        {
            for (int i = 0; i < 127; ++i)
            {
                odd.setSample(0, i, 0);
                odd.setSample(1, i, 0.33 * std::sin(juce::MathConstants<double>::twoPi * 80 * (b * 127 + i) / rate));
            }
            guitarA->processBlock(odd, midi);
        }
        hub.runAutoMix(genre, false, true);
        const auto slot = guitarA->getMySlot();
        const double duration = slot->getScannedSeconds();
        check(rate == 44100 ? 29 : 30, "Right-only signal with odd block size",
              std::abs(duration - 50800 / rate) < 0.05 && std::abs(slot->fullTrueMaxPeak.load() - 0.33) < 0.002,
              std::to_string(static_cast<int>(rate)) + " Hz, seconds=" + std::to_string(duration));
    }
}

template <typename Check>
void checkLayerStack(Check check)
{
    using namespace NMix;
    auto master = std::make_unique<NMixAudioProcessor>();
    setParam(*master, params::kInstanceRole, 1);
    master->prepareToPlay(kSr, kBlock);
    auto& hub = master->getHub();
    hub.setGlobalPhaseLinear(false);
    std::array<std::unique_ptr<NMixAudioProcessor>, 32> tracks;
    for (auto& t : tracks)
    {
        t = std::make_unique<NMixAudioProcessor>();
        t->setCustomTrackName("Bass");
        t->prepareToPlay(kSr, kBlock);
    }
    juce::AudioBuffer<float> buf(2, kBlock), sum(2, kBlock);
    juce::MidiBuffer midi;
    float peak = 0, post = 0;
    for (int b = 0; b < 100; ++b)
    {
        if (b == 48) hub.runAutoMix(GenreId::TranceProg, true, true);
        sum.clear();
        for (auto& t : tracks)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float x = 0.15 * std::sin(juce::MathConstants<double>::twoPi * 80 * (b * kBlock + i) / kSr);
                buf.setSample(0, i, x);
                buf.setSample(1, i, x);
            }
            t->processBlock(buf, midi);
            for (int c = 0; c < 2; ++c) sum.addFrom(c, 0, buf, c, 0, kBlock);
        }
        if (b >= 70) peak = std::max(peak, sum.getMagnitude(0, kBlock));
        master->processBlock(sum, midi);
        if (b >= 70) post = std::max(post, sum.getMagnitude(0, kBlock));
    }
    int shifted = 0;
    for (auto& t : tracks)
        if (std::abs(t->getDsp().readTrackStateFromParams().alignDelayMs) > 0.01f ||
            t->getDsp().readTrackStateFromParams().alignInvert) ++shifted;
    std::ostringstream s;
    s << "shifted=" << shifted << ", pre-master=" << 20 * std::log10(peak) << " dBFS, master=" << 20 * std::log10(post) << " dBFS";
    check(31, "32 coherent tracks, no speculative timing edits",
          hub.getMasterSummary().numTracks == 32 && shifted == 0 && peak > 0.12f && peak < 1 && post <= 0.90f, s.str());

    AnalyticalPhaseEngine engine;
    engine.prepare(kSr);
    FilterCascadeSpec spec;
    spec.eqOn = true;
    std::array<float, 61> l {}, r {};
    bool valid = true;
    for (int b = 0; b < 100; ++b)
    {
        spec.hmfGainDb = (b % 13) - 6.0;
        if ((b % 4) == 0) engine.requestUpdate(spec);
        else engine.updateSynchronous(spec);
        l.fill(0.1f); r.fill(-0.1f);
        engine.processStereo(l.data(), r.data(), static_cast<int>(l.size()), true);
        for (size_t i = 0; i < l.size(); ++i)
            valid &= std::isfinite(l[i]) && std::abs(l[i]) < 0.8f && std::abs(l[i] + r[i]) < 1.0e-5f;
    }
    check(32, "Fast coefficient changes during phase crossfades", valid, "100 updates, 61 samples per block");
}

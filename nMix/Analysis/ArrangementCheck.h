#pragma once

// Four bars with a quiet opening, full ensemble and a silent tail. The lead
// is a harmonic test signal. Nothing in this fixture is a recorded performance.
template <typename Check>
void checkArrangement(Check check)
{
    using namespace NMix;
    constexpr int n = 6;
    const char* names[n] { "Kick", "Bass", "Snare", "Lead Vocal", "Guitar", "Pad" };
    std::array<std::unique_ptr<NMixAudioProcessor>, n> tracks;
    auto master = std::make_unique<NMixAudioProcessor>();
    setParam(*master, params::kInstanceRole, 1);
    master->setNonRealtime(true);
    master->prepareToPlay(kSr, kBlock);
    auto& hub = master->getHub();
    hub.setGlobalPhaseLinear(true);
    for (int j = 0; j < n; ++j)
    {
        tracks[j] = std::make_unique<NMixAudioProcessor>();
        tracks[j]->setCustomTrackName(names[j]);
        tracks[j]->setNonRealtime(true);
        tracks[j]->prepareToPlay(kSr, kBlock);
    }
    struct Render
    {
        std::array<double, n> energy {};
        double left {}, right {};
        float peak {}, bus {};
        double leadVsGuitar() const { return 10 * std::log10(energy[3] / energy[4]); }
        double balance() const { return 10 * std::log10(left / right); }
    };
    auto render = [&]() {
        Render stats;
        juce::AudioBuffer<float> sum(2, kBlock), buf(2, kBlock);
        juce::MidiBuffer midi;
        uint32_t seed = 321;
        for (int block = 0; block < 820; ++block)
        {
            sum.clear();
            const bool chorus = block >= 400 && block < 740;
            for (int j = 0; j < n; ++j)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const double t = (block * kBlock + i) / kSr;
                    const double beat = std::fmod(t, 0.5);
                    constexpr double roots[] { 55.0, 43.65, 65.41, 49.0 };
                    const double root = roots[static_cast<int>(t / 2) % 4];
                    auto sine = [t](double hz) { return std::sin(juce::MathConstants<double>::twoPi * hz * t); };
                    double m = 0, side = 0;
                    if (t < 8)
                    {
                        switch (j)
                        {
                            case 0: m = 0.36 * std::exp(-18 * beat) * std::sin(345 * beat + 7 * (1 - std::exp(-90 * beat))); break;
                            case 1: m = 0.055 * (sine(root) + 0.22 * sine(root * 2)) * std::min(1.0, beat * 8); break;
                            case 2:
                                seed = seed * 1664525u + 1013904223u;
                                if (t >= 4 && std::fmod(t, 1.0) >= 0.5)
                                    m = 0.28 * std::exp(-24 * beat) * (sine(185) + static_cast<int32_t>(seed) / 2147483648.0);
                                break;
                            case 3:
                                if (t > 1.5)
                                    m = 0.069 * (sine(root * 4) + 0.38 * sine(root * 12) + 0.22 * sine(root * 32)) * (0.65 + 0.35 * sine(2));
                                break;
                            case 4: m = 0.49 * std::tanh(1.3 * sine(6 * root) + sine(16 * root) + 0.8 * sine(38 * root)); break;
                            case 5:
                                if (t >= 4)
                                {
                                    m = 0.085 * (sine(5 * root) + sine(8 * root));
                                    side = 0.061 * (sine(5 * root + 1.3) + sine(8 * root - 1.7));
                                }
                                break;
                        }
                    }
                    buf.setSample(0, i, static_cast<float>(m + side));
                    buf.setSample(1, i, static_cast<float>(m - side));
                }
                tracks[j]->processBlock(buf, midi);
                for (int c = 0; c < 2; ++c)
                {
                    const double rms = buf.getRMSLevel(c, 0, kBlock);
                    if (chorus) stats.energy[j] += rms * rms;
                    sum.addFrom(c, 0, buf, c, 0, kBlock);
                }
            }
            stats.bus = std::max(stats.bus, sum.getMagnitude(0, kBlock));
            master->processBlock(sum, midi);
            stats.peak = std::max(stats.peak, sum.getMagnitude(0, kBlock));
            if (chorus)
            {
                stats.left += std::pow(sum.getRMSLevel(0, 0, kBlock), 2);
                stats.right += std::pow(sum.getRMSLevel(1, 0, kBlock), 2);
            }
        }
        return stats;
    };
    const auto initial = render();
    hub.runAutoMix(GenreId::ModernPop, true, true);
    const auto mixed = render();
    std::ostringstream desc;
    desc << std::fixed << std::setprecision(2)
         << "lead/guitar=" << initial.leadVsGuitar() << " -> " << mixed.leadVsGuitar()
         << " dB, L/R=" << mixed.balance() << " dB, bus=" << 20 * std::log10(mixed.bus)
         << " dBFS, master=" << 20 * std::log10(mixed.peak) << " dBFS";
    const bool ok = initial.leadVsGuitar() < -10 && mixed.leadVsGuitar() > -3 && mixed.leadVsGuitar() < 8
                 && std::abs(mixed.balance()) < 1.5 && mixed.peak > 0.1f && mixed.peak <= 0.90f && mixed.bus < 1;
    check(24, "Six-track arrangement through TRACK and MASTER", ok, desc.str());
}

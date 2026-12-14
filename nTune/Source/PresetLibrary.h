#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"

namespace NTune::presets
{
struct PresetSpec
{
    const char* name;
    const char* category;
    int key;            // 0..11 (C..B)
    int scale;          // 0..6 (Chromatic, Major, Minor, Dorian, Pentatonic, Custom, Bypass)
    float retuneSpeed;  // 0..100 ms
    float humanize;     // 0..100 %
    float vibrato;      // 0..100 %
    float formant;      // -12..+12 st
    float detune;       // -50..+50 cents
    float mix;            // 0..100 %
    float output;         // -12..+12 dB
    float amount;         // 0..100 %
    float tolerance;      // 0..50 cents
    float noteTransition; // 0..100 ms
};

inline constexpr std::array<PresetSpec, 14> kFactoryPresets {{
    // Vocal Tuning (5)
    {
        "Modern Pop Hard-Tune", "Vocal Tuning",
        0, 1, 0.0f, 0.0f, 15.0f, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, 0.0f, 0.0f
    },
    {
        "Transparent Vocal Polish", "Vocal Tuning",
        0, 1, 28.0f, 35.0f, 75.0f, 0.0f, 0.0f, 100.0f, 0.0f, 90.0f, 8.0f, 18.0f
    },
    {
        "Natural Ballad", "Vocal Tuning",
        0, 1, 45.0f, 55.0f, 90.0f, 0.0f, 0.0f, 100.0f, 0.0f, 80.0f, 14.0f, 28.0f
    },
    {
        "R&B Silk Glide", "Vocal Tuning",
        9, 2, 16.0f, 22.0f, 80.0f, -0.5f, 0.0f, 100.0f, 0.0f, 95.0f, 6.0f, 22.0f
    },
    {
        "Trap / Hyperpop Snap", "Vocal Tuning",
        0, 2, 0.0f, 0.0f, 0.0f, 1.5f, 0.0f, 100.0f, 0.5f, 100.0f, 0.0f, 0.0f
    },

    // Creative & Formant (4)
    {
        "Deep Formant Octave", "Creative & Formant",
        0, 2, 8.0f, 10.0f, 30.0f, -7.0f, -4.0f, 100.0f, 1.0f, 100.0f, 0.0f, 8.0f
    },
    {
        "Chipmunk Air Lift", "Creative & Formant",
        0, 1, 5.0f, 5.0f, 20.0f, 7.0f, 0.0f, 100.0f, 0.0f, 100.0f, 0.0f, 6.0f
    },
    {
        "Gender Bender Down", "Creative & Formant",
        0, 0, 20.0f, 30.0f, 65.0f, -4.5f, 0.0f, 100.0f, 0.5f, 95.0f, 5.0f, 12.0f
    },
    {
        "Gender Bender Up", "Creative & Formant",
        0, 0, 20.0f, 30.0f, 65.0f, 4.0f, 0.0f, 100.0f, 0.0f, 95.0f, 5.0f, 12.0f
    },

    // Natural & Subtle (4)
    {
        "Subtle Chorus Detune", "Natural & Subtle",
        0, 0, 18.0f, 25.0f, 60.0f, 0.0f, 12.0f, 55.0f, 0.0f, 85.0f, 10.0f, 14.0f
    },
    {
        "Acoustic Intonation", "Natural & Subtle",
        0, 0, 55.0f, 65.0f, 100.0f, 0.0f, 0.0f, 85.0f, 0.0f, 70.0f, 16.0f, 30.0f
    },
    {
        "Chromatic Studio Lock", "Natural & Subtle",
        0, 0, 12.0f, 15.0f, 50.0f, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, 4.0f, 10.0f
    },
    {
        "Pentatonic Hook", "Vocal Tuning",
        0, 4, 4.0f, 10.0f, 35.0f, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, 0.0f, 4.0f
    },

    // Utility (1)
    {
        "Monitor / Bypass", "Utility",
        0, 6, 25.0f, 20.0f, 50.0f, 0.0f, 0.0f, 100.0f, 0.0f, 100.0f, 0.0f, 10.0f
    }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index, bool withUndo = true)
{
    if (index < 0 || index >= static_cast<int>(kFactoryPresets.size()))
        return;

    const auto& s = kFactoryPresets[static_cast<size_t>(index)];
    if (withUndo)
    {
        if (auto* um = apvts.undoManager)
            um->beginNewTransaction(juce::String("Load ") + s.name);
    }

    auto setP = [&](const char* id, float val)
    {
        if (auto* p = apvts.getParameter(id))
            p->setValueNotifyingHost(p->convertTo0to1(val));
    };

    setP(params::kPower,       1.0f);
    setP(params::kKey,         static_cast<float>(s.key));
    setP(params::kScale,       static_cast<float>(s.scale));
    setP(params::kRetuneSpeed, s.retuneSpeed);
    setP(params::kHumanize,    s.humanize);
    setP(params::kVibrato,     s.vibrato);
    setP(params::kFormant,     s.formant);
    setP(params::kDetune,      s.detune);
    setP(params::kMix,            s.mix);
    setP(params::kOutput,         s.output);
    setP(params::kAmount,         s.amount);
    setP(params::kTolerance,      s.tolerance);
    setP(params::kNoteTransition, s.noteTransition);
    setP(params::kUnvoicedBypass, 1.0f);
    setP(params::kScaleMask,      4095.0f);
}
} // namespace NTune::presets

#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"

namespace NVerb::presets
{
struct FactoryPreset
{
    const char* name;
    const char* category;
    int   mode;         // 0=PLATE, 1=HALL, 2=ROOM, 3=CHAMBER, 4=SHIMMER, 5=NONLIN, 6=SPRING, 7=BLACKHOLE
    float decay;        // 0.2..20.0 s
    float preDelay;     // 0..250 ms
    bool  preDelaySync;
    float size;         // 20..150 %
    float diffusion;    // 0..100 %
    float dampFreq;     // 1000..20000 Hz
    float modRate;      // 0.1..5.0 Hz
    float modDepth;     // 0..100 %
    float hpfFreq;      // 20..800 Hz
    float lpfFreq;      // 1000..20000 Hz
    float lowShelfDb;   // -12..+12 dB
    float highShelfDb;  // -12..+12 dB
    float duckAmount;   // 0..100 %
    float duckRelease;  // 20..500 ms
    float width;        // 0..200 %
    float mix;          // 0..100 %
    bool  freeze;
    bool  killDry;
    float erLevel  { 50.0f }; // 0..100 %
    float bassMult { 1.0f };  // 0.5..2.0 x
    float highMult { 1.0f };  // 0.25..1.5 x
};

inline constexpr std::array<FactoryPreset, 19> kFactoryPresets {{
    // 01 Vocals
    { "Velvet Vocal Plate", "01 Vocals",
      params::kPlate, 2.2f, 28.0f, false, 95.0f, 84.0f, 7600.0f,
      0.85f, 34.0f, 180.0f, 11500.0f, -1.5f, 2.0f, 38.0f, 220.0f, 118.0f, 28.0f, false, false },

    { "Lead Vox Ducking Hall", "01 Vocals",
      params::kHall, 3.1f, 36.0f, false, 110.0f, 82.0f, 6200.0f,
      0.65f, 38.0f, 200.0f, 10500.0f, -2.0f, 1.8f, 58.0f, 190.0f, 125.0f, 34.0f, false, false },

    { "Intimate Vocal Room", "01 Vocals",
      params::kRoom, 0.85f, 14.0f, false, 72.0f, 70.0f, 8400.0f,
      0.50f, 18.0f, 150.0f, 13000.0f, 0.5f, 1.0f, 22.0f, 140.0f, 95.0f, 24.0f, false, false },

    { "Airy Backing Shimmer", "01 Vocals",
      params::kShimmer, 4.6f, 45.0f, false, 122.0f, 88.0f, 11000.0f,
      0.90f, 46.0f, 260.0f, 15500.0f, -3.0f, 3.5f, 45.0f, 260.0f, 145.0f, 32.0f, false, false },

    // 02 Drums & Rooms
    { "Studio Live Room", "02 Drums & Rooms",
      params::kRoom, 0.72f, 8.0f, false, 88.0f, 76.0f, 6400.0f,
      0.40f, 12.0f, 90.0f, 10200.0f, 1.5f, 0.0f, 0.0f, 160.0f, 105.0f, 26.0f, false, false },

    { "Punchy Drum Chamber", "02 Drums & Rooms",
      params::kChamber, 1.15f, 16.0f, false, 92.0f, 80.0f, 5200.0f,
      0.55f, 20.0f, 110.0f, 8500.0f, 2.0f, -1.0f, 28.0f, 120.0f, 115.0f, 30.0f, false, false },

    { "80s Snare Plate", "02 Drums & Rooms",
      params::kPlate, 1.85f, 24.0f, false, 105.0f, 92.0f, 9200.0f,
      1.10f, 28.0f, 150.0f, 12500.0f, -1.0f, 2.5f, 18.0f, 100.0f, 132.0f, 34.0f, false, false },

    { "Tight Wood Ambience", "02 Drums & Rooms",
      params::kRoom, 0.42f, 4.0f, false, 58.0f, 64.0f, 4800.0f,
      0.30f, 8.0f, 120.0f, 9000.0f, 1.0f, -1.5f, 0.0f, 130.0f, 88.0f, 22.0f, false, false },

    // 03 Halls & Plates
    { "Grand Concert Hall", "03 Halls & Plates",
      params::kHall, 3.4f, 32.0f, false, 118.0f, 85.0f, 5800.0f,
      0.62f, 36.0f, 75.0f, 11200.0f, 1.0f, 0.5f, 15.0f, 240.0f, 122.0f, 36.0f, false, false },

    { "Warm Scoring Stage", "03 Halls & Plates",
      params::kHall, 2.6f, 26.0f, false, 108.0f, 80.0f, 4400.0f,
      0.48f, 28.0f, 65.0f, 8800.0f, 2.2f, -2.0f, 0.0f, 200.0f, 112.0f, 30.0f, false, false },

    { "Dark Cinema Chamber", "03 Halls & Plates",
      params::kChamber, 2.9f, 22.0f, false, 112.0f, 86.0f, 3200.0f,
      0.52f, 32.0f, 95.0f, 6200.0f, 2.5f, -3.5f, 20.0f, 250.0f, 128.0f, 38.0f, false, false },

    { "Cathedral Stone Hall", "03 Halls & Plates",
      params::kHall, 7.8f, 48.0f, false, 142.0f, 90.0f, 4600.0f,
      0.42f, 42.0f, 80.0f, 9600.0f, 1.5f, -1.0f, 30.0f, 300.0f, 138.0f, 44.0f, false, false },

    // 04 Ambient & Shimmer
    { "Celestial Octave Shimmer", "04 Ambient & Shimmer",
      params::kShimmer, 8.5f, 40.0f, false, 130.0f, 90.0f, 11800.0f,
      0.80f, 52.0f, 140.0f, 16500.0f, -1.5f, 3.0f, 25.0f, 320.0f, 155.0f, 48.0f, false, false },

    { "Deep Space Drift", "04 Ambient & Shimmer",
      params::kShimmer, 14.0f, 65.0f, false, 148.0f, 94.0f, 7800.0f,
      0.35f, 64.0f, 120.0f, 12800.0f, 2.0f, 1.5f, 35.0f, 380.0f, 175.0f, 56.0f, false, false },

    { "Synced Ambient Pulse", "04 Ambient & Shimmer",
      params::kPlate, 5.2f, 125.0f, true, 124.0f, 86.0f, 8800.0f,
      1.25f, 48.0f, 160.0f, 13500.0f, -1.0f, 2.0f, 52.0f, 220.0f, 148.0f, 42.0f, false, false },

    // 05 Signature Spaces (NONLIN / SPRING / BLACKHOLE)
    { "80s Gated Snare Room", "02 Drums & Rooms",
      params::kNonlin, 1.1f, 12.0f, false, 88.0f, 86.0f, 7800.0f,
      0.45f, 14.0f, 130.0f, 12000.0f, 1.0f, 2.0f, 0.0f, 120.0f, 124.0f, 36.0f, false, false,
      72.0f, 0.85f, 0.90f },

    { "Vintage Surf Spring Tank", "03 Halls & Plates",
      params::kSpring, 2.2f, 4.0f, false, 96.0f, 42.0f, 5400.0f,
      0.60f, 22.0f, 140.0f, 8200.0f, -1.5f, 1.5f, 0.0f, 160.0f, 110.0f, 34.0f, false, false,
      35.0f, 0.75f, 0.80f },

    { "Event Horizon Blackhole", "04 Ambient & Shimmer",
      params::kBlackhole, 11.5f, 48.0f, false, 138.0f, 94.0f, 8600.0f,
      0.42f, 68.0f, 95.0f, 13500.0f, 1.5f, 1.0f, 28.0f, 320.0f, 165.0f, 48.0f, false, false,
      25.0f, 1.25f, 1.20f },

    { "Init Studio Hall", "04 Ambient & Shimmer",
      params::kHall, 2.4f, 22.0f, false, 100.0f, 78.0f, 6800.0f,
      0.75f, 32.0f, 85.0f, 12500.0f, 0.0f, 0.0f, 0.0f, 180.0f, 100.0f, 32.0f, false, false }
}};

inline void applyPreset(juce::AudioProcessorValueTreeState& apvts, const FactoryPreset& pr, bool respectMixLock = true)
{
    auto setP = [&](const char* id, float plain) {
        nbundle::dsp::setParamPlain(apvts, id, plain);
    };

    const bool keepMix = respectMixLock && nbundle::dsp::loadBool(apvts, params::mixLock, false);

    setP(params::power,        1.0f);
    setP(params::mode,         static_cast<float>(pr.mode));
    setP(params::decay,        pr.decay);
    setP(params::preDelay,     pr.preDelay);
    setP(params::preDelaySync, pr.preDelaySync ? 1.0f : 0.0f);
    setP(params::size,         pr.size);
    setP(params::diffusion,    pr.diffusion);
    setP(params::dampFreq,     pr.dampFreq);
    setP(params::erLevel,      pr.erLevel);
    setP(params::bassMult,     pr.bassMult);
    setP(params::highMult,     pr.highMult);
    setP(params::modRate,      pr.modRate);
    setP(params::modDepth,     pr.modDepth);
    setP(params::hpfFreq,      pr.hpfFreq);
    setP(params::lpfFreq,      pr.lpfFreq);
    setP(params::lowShelfDb,   pr.lowShelfDb);
    setP(params::highShelfDb,  pr.highShelfDb);
    setP(params::duckAmount,   pr.duckAmount);
    setP(params::duckRelease,  pr.duckRelease);
    setP(params::width,        pr.width);
    if (!keepMix)
        setP(params::mix,      pr.mix);
    setP(params::outputGain,   0.0f);
    setP(params::freeze,       pr.freeze ? 1.0f : 0.0f);
    setP(params::killDry,      pr.killDry ? 1.0f : 0.0f);
}
} // namespace NVerb::presets

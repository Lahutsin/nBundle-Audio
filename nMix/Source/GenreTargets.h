#pragma once

#include "Parameters.h"
#include <array>
#include <cmath>
#include <vector>

namespace NMix
{
inline constexpr int kSpecBands = 32;

// 32 log-spaced 1/3-octave band center frequencies from 25 Hz to 18.5 kHz
inline constexpr std::array<float, kSpecBands> kBandCentersHz {
    25.0f, 31.5f, 40.0f, 50.0f, 63.0f, 80.0f, 100.0f, 125.0f,
    160.0f, 200.0f, 250.0f, 315.0f, 400.0f, 500.0f, 630.0f, 800.0f,
    1000.0f, 1250.0f, 1600.0f, 2000.0f, 2500.0f, 3150.0f, 4000.0f, 5000.0f,
    6300.0f, 8000.0f, 10000.0f, 12500.0f, 15000.0f, 16500.0f, 17500.0f, 18500.0f
};

struct GenreTonalCurve
{
    GenreId id;
    const char* name;
    const char* subtitle;
    // Relative spectral balance (dB relative to 1 kHz = 0 dB) across 32 log bands
    std::array<float, kSpecBands> centerDb;
    float corridorHalfDb;   // Half-width of ideal tonal balance corridor (+/- dB)
    float targetLufs;       // Commercial mastering integrated loudness target
    float masterGlue;       // Recommended bus glue %
    float masterColor;      // Recommended tape sheen %
    float masterWidth;      // Recommended master width %
};

struct RoleStageTemplate
{
    float pan;           // -100..+100
    float depth;         // 0..100 (0=front, 100=far back)
    float widthPct;      // 0..200
    float gainOffsetDb;  // Relative mix balance offset
    float hpfHz;
    float lpfHz;
    float eqLowGain;
    float eqLmfGain;
    float eqHmfGain;
    float eqHighGain;
    CompStyle compStyle;
    float compThresh;
    float compRatio;
    float transientPunch;
    bool satOn;
    SatModel satModel;
    float satDrive;
    float monoMakerHz;
    float reverbSend;
    float delaySend;
    // Dynamic Macro intents per role
    float sculptAmt;     // 0..100% Real-time 8-band Dynamic Spectral Sculptor
    float densityAmt;    // 0..100% Surgical Upward Compression (Presence/Fullness)
    float clipperAmt;    // 0..100% Multiband ADAA Soft Clipper (Punch/Headroom)
};

// 8-band Dynamic Spectral Sculpting Studio Target Contours (per-instrument reference)
// Bands: [0]=65Hz, [1]=140Hz, [2]=300Hz, [3]=650Hz, [4]=1.4kHz, [5]=3.0kHz, [6]=6.2kHz, [7]=12.0kHz
// Values are target dB relative to the track's own midrange energy anchor.
inline constexpr std::array<double, 8> kSculptBandFreqs { 65.0, 140.0, 300.0, 650.0, 1400.0, 3000.0, 6200.0, 12000.0 };
inline constexpr int kSculptSpecBins[8][2] = {
    { 3, 5 }, { 6, 8 }, { 9, 12 }, { 13, 15 }, { 16, 18 }, { 19, 22 }, { 23, 25 }, { 26, 29 }
};

inline std::array<float, 8> getRoleSculptorTarget(TrackRole role) noexcept
{
    switch (role)
    {
        // Glossy forward modern vocal: clean sub/mud, warm chest, clear 3k presence, silky air
        case TrackRole::Vocal:   return { -16.0f, -4.5f, -2.5f,  0.0f,  0.5f,  1.8f,  0.2f,  1.2f };
        // Tight modern punchy kick: huge sub, hollowed 300-650 boxiness, clean beater attack
        case TrackRole::Kick:    return {   8.5f,  4.0f, -4.5f, -5.0f, -2.5f,  0.5f, -3.5f, -8.0f };
        // Solid sub/bass: strong 65-140Hz weight, clean low-mid, articulate 1.4k growl, smooth top
        case TrackRole::Bass:    return {   7.5f,  5.5f, -2.0f, -2.0f,  0.5f, -2.5f, -7.0f, -12.0f };
        // Snappy commercial snare: solid 180Hz punch, clean 650Hz ring, crisp 3k crack + wire air
        case TrackRole::Snare:   return { -12.0f,  2.5f, -1.5f, -2.5f,  0.0f,  2.2f,  1.4f, -1.0f };
        // Balanced drum overheads/kit: tight bottom, clean low-mids, crisp cymbals
        case TrackRole::Drums:   return {   2.0f,  2.5f, -2.2f, -1.5f,  0.0f,  1.2f,  1.0f, -1.5f };
        // Clean/driven guitar: zero sub mud, sculpted 300Hz, articulate 1.4-3k bite, smooth non-fizzy 6k
        case TrackRole::Guitar:  return { -14.0f, -2.0f, -1.8f,  0.0f,  1.2f,  1.5f, -1.8f, -6.5f };
        // Warm balanced keys/piano/synths
        case TrackRole::Keys:    return {  -6.0f,  0.5f, -1.2f,  0.0f,  0.4f,  0.5f, -1.0f, -3.2f };
        // Recessed lush backing vocals: zero low-mid clutter, gentle top
        case TrackRole::BackVox: return { -18.0f, -8.0f, -3.5f, -0.5f,  0.0f, -0.5f, -1.5f, -1.0f };
        // Wide silky pads: clean sub/mud, smooth midrange, airy sheen
        case TrackRole::Pads:    return { -12.0f, -3.0f, -2.5f, -0.5f,  0.0f, -1.2f, -1.8f, -2.8f };
        // Atmospheric FX
        case TrackRole::Fx:      return { -10.0f, -3.0f, -2.0f,  0.0f,  0.5f,  0.5f, -0.5f, -2.0f };
        case TrackRole::Auto:
        default:                 return {   1.5f,  2.0f,  0.0f,  0.0f,  0.0f, -0.5f, -1.8f, -3.5f };
    }
}

// Generates commercial reference-grounded 32-band tonal balance curves (АЧХ) across 24 genres & sub-genres.
// 9-anchor ISO-226 / commercial master profiles (31.5, 50, 90, 200, 500, 1000, 2500, 6300, 12500 Hz)
// normalized around 1 kHz = 0 dB (pink-noise baseline ~ -3..-4 dB/oct, tailored per sub-genre).
inline GenreTonalCurve getGenreTonalCurve(GenreId g) noexcept
{
    GenreTonalCurve c {};
    c.id = g;
    c.name = genreName(g);
    c.corridorHalfDb = 3.2f;
    c.targetLufs = -9.5f;
    c.masterGlue = 32.0f;
    c.masterColor = 20.0f;
    c.masterWidth = 104.0f;

    // 9 anchor points (dB relative to 1 kHz):
    // [0]=31.5Hz, [1]=50Hz, [2]=90Hz, [3]=200Hz, [4]=500Hz, [5]=1kHz, [6]=2.5kHz, [7]=6.3kHz, [8]=12.5kHz
    std::array<float, 9> a { 4.0f, 5.4f, 5.8f, 1.6f, 0.4f, 0.0f, -0.5f, -1.6f, -3.0f };

    switch (g)
    {
        // --- POP & VOCAL ---
        case GenreId::ModernPop:
            c.subtitle = "Punchy Sub, Glossy Air, Forward Vocals";
            a = { 4.0f, 5.4f, 5.8f, 1.6f, 0.4f, 0.0f, -0.5f, -1.6f, -3.0f };
            c.targetLufs = -8.5f; c.masterGlue = 34.0f; c.masterColor = 18.0f; c.masterWidth = 106.0f;
            break;
        case GenreId::Synthwave:
            c.subtitle = "80s Analog Bass, Warm Chorus Mids, Gated Snare Sheen";
            a = { 3.8f, 5.6f, 6.2f, 2.6f, 0.8f, 0.0f, -0.4f, -1.8f, -4.0f };
            c.targetLufs = -9.0f; c.masterGlue = 36.0f; c.masterColor = 38.0f; c.masterWidth = 112.0f;
            break;
        case GenreId::Hyperpop:
            c.subtitle = "Distorted Sub-Punch, Ultra-Bright Hyper-Top, Max Energy";
            a = { 5.8f, 7.2f, 6.6f, 0.6f, -0.4f, 0.0f, 0.8f, 0.2f, -1.2f };
            c.corridorHalfDb = 3.0f; c.targetLufs = -6.5f; c.masterGlue = 48.0f; c.masterColor = 30.0f; c.masterWidth = 114.0f;
            break;
        case GenreId::KPopDance:
            c.subtitle = "Tight Club Sub, Ultra-Clean Mid Pocket, Crisp Vocal Gloss";
            a = { 5.0f, 6.4f, 6.2f, 0.8f, 0.0f, 0.0f, 0.2f, -0.8f, -2.0f };
            c.corridorHalfDb = 2.8f; c.targetLufs = -7.5f; c.masterGlue = 40.0f; c.masterColor = 16.0f; c.masterWidth = 110.0f;
            break;

        // --- HIP-HOP, R&B & URBAN ---
        case GenreId::HipHopTrap:
            c.subtitle = "Heavy 808 Sub, Crisp Hi-Hat Rolls, Scooped Low-Mids";
            a = { 7.8f, 8.8f, 7.2f, 0.8f, -0.4f, 0.0f, -0.8f, -1.2f, -2.2f };
            c.targetLufs = -8.0f; c.masterGlue = 38.0f; c.masterColor = 25.0f; c.masterWidth = 104.0f;
            break;
        case GenreId::BoomBap:
            c.subtitle = "Woody 90Hz Kick Knock, Warm Vinyl Low-Mids, Smooth Top";
            a = { 2.6f, 5.2f, 6.8f, 3.6f, 1.4f, 0.0f, -1.2f, -3.6f, -7.2f };
            c.corridorHalfDb = 3.4f; c.targetLufs = -10.5f; c.masterGlue = 42.0f; c.masterColor = 46.0f; c.masterWidth = 98.0f;
            break;
        case GenreId::UkDrill:
            c.subtitle = "Sliding Sub-808 Pressure, Razor Kick, Dark Crisp Hats";
            a = { 8.2f, 9.2f, 7.6f, 0.4f, -0.6f, 0.0f, -0.4f, -0.8f, -1.8f };
            c.corridorHalfDb = 3.0f; c.targetLufs = -8.5f; c.masterGlue = 42.0f; c.masterColor = 22.0f; c.masterWidth = 106.0f;
            break;
        case GenreId::RnbNeoSoul:
            c.subtitle = "Plush Deep Sub, Warm Vocal Body, Silky 12k Air Lift";
            a = { 5.8f, 7.0f, 6.2f, 2.4f, 0.8f, 0.0f, -1.4f, -2.0f, -2.4f };
            c.corridorHalfDb = 3.4f; c.targetLufs = -10.0f; c.masterGlue = 28.0f; c.masterColor = 28.0f; c.masterWidth = 106.0f;
            break;
        case GenreId::ReggaetonAfro:
            c.subtitle = "Dembow Sub-Low Bounce, Clear Vocal Mid, Warm Percussion";
            a = { 6.6f, 7.8f, 7.0f, 1.4f, 0.2f, 0.0f, -0.8f, -1.8f, -3.2f };
            c.targetLufs = -8.5f; c.masterGlue = 38.0f; c.masterColor = 22.0f; c.masterWidth = 105.0f;
            break;

        // --- ELECTRONIC / EDM ---
        case GenreId::EdmClub:
            c.subtitle = "Club Sub Energy, Wide Supersaws, Bright Transient Top";
            a = { 6.8f, 7.8f, 6.8f, 0.6f, -0.2f, 0.0f, -0.2f, -0.9f, -2.0f };
            c.corridorHalfDb = 3.0f; c.targetLufs = -7.0f; c.masterGlue = 42.0f; c.masterColor = 22.0f; c.masterWidth = 112.0f;
            break;
        case GenreId::TechHouse:
            c.subtitle = "Locked 60-110Hz Groove, Clean Scooped Low-Mids, Crisp Claps";
            a = { 5.6f, 7.2f, 7.6f, 1.2f, -0.6f, 0.0f, -0.4f, -1.0f, -2.4f };
            c.corridorHalfDb = 2.8f; c.targetLufs = -7.0f; c.masterGlue = 44.0f; c.masterColor = 20.0f; c.masterWidth = 106.0f;
            break;
        case GenreId::TechnoPeak:
            c.subtitle = "Hypnotic Sub Rumble, Industrial 100Hz Kick, Metallic Top";
            a = { 7.6f, 8.6f, 8.0f, 0.8f, -0.8f, 0.0f, 0.4f, -0.4f, -1.8f };
            c.corridorHalfDb = 3.0f; c.targetLufs = -6.5f; c.masterGlue = 48.0f; c.masterColor = 32.0f; c.masterWidth = 108.0f;
            break;
        case GenreId::DrumAndBass:
            c.subtitle = "Deep Rolling Sine Sub, Fast Breakbeat Snap, Crisp 10k Air";
            a = { 7.8f, 8.4f, 6.4f, 0.4f, -0.4f, 0.0f, 0.2f, -0.5f, -1.6f };
            c.corridorHalfDb = 2.9f; c.targetLufs = -7.5f; c.masterGlue = 44.0f; c.masterColor = 24.0f; c.masterWidth = 110.0f;
            break;
        case GenreId::DubstepBass:
            c.subtitle = "Massive Mono Sub Anchor, Aggressive Mid Growls, Bright Hats";
            a = { 8.2f, 8.8f, 7.0f, 1.0f, -0.4f, 0.0f, 0.6f, -0.2f, -1.6f };
            c.corridorHalfDb = 3.0f; c.targetLufs = -6.5f; c.masterGlue = 48.0f; c.masterColor = 28.0f; c.masterWidth = 114.0f;
            break;
        case GenreId::TranceProg:
            c.subtitle = "Rolling Off-Beat Bass, Euphoric Wide Pads, Shimmering Leads";
            a = { 5.6f, 6.8f, 6.2f, 1.2f, 0.2f, 0.0f, 0.0f, -0.8f, -2.2f };
            c.corridorHalfDb = 3.0f; c.targetLufs = -7.5f; c.masterGlue = 40.0f; c.masterColor = 18.0f; c.masterWidth = 116.0f;
            break;

        // --- ROCK & METAL ---
        case GenreId::RockLive:
            c.subtitle = "Warm Punch, Rich Guitar Mids, Natural Cymbal Top";
            a = { 0.8f, 2.2f, 4.4f, 2.8f, 1.0f, 0.0f, -0.3f, -2.6f, -5.5f };
            c.targetLufs = -9.5f; c.masterGlue = 40.0f; c.masterColor = 32.0f; c.masterWidth = 102.0f;
            break;
        case GenreId::IndieAltRock:
            c.subtitle = "Organic Midrange Body, Tape Warmth, Relaxed Presence";
            a = { 0.4f, 2.0f, 4.0f, 3.0f, 1.4f, 0.0f, -0.8f, -3.2f, -6.4f };
            c.corridorHalfDb = 3.5f; c.targetLufs = -10.5f; c.masterGlue = 34.0f; c.masterColor = 38.0f; c.masterWidth = 104.0f;
            break;
        case GenreId::MetalTight:
            c.subtitle = "Tight Controlled Sub, Aggressive 3k Bite, Focused Width";
            a = { 1.6f, 3.0f, 5.2f, 1.6f, -0.2f, 0.0f, 0.8f, -1.6f, -4.2f };
            c.corridorHalfDb = 2.9f; c.targetLufs = -8.0f; c.masterGlue = 44.0f; c.masterColor = 28.0f; c.masterWidth = 104.0f;
            break;
        case GenreId::MetalDjent:
            c.subtitle = "Drop-Tuned Chug, Carved 350Hz Mud, Razor 3.2k Pick Attack";
            a = { 2.4f, 3.8f, 5.6f, 1.0f, -0.8f, 0.0f, 1.4f, -1.2f, -3.8f };
            c.corridorHalfDb = 2.8f; c.targetLufs = -7.5f; c.masterGlue = 48.0f; c.masterColor = 24.0f; c.masterWidth = 106.0f;
            break;

        // --- GROOVE, JAZZ & ACOUSTIC ---
        case GenreId::FunkDisco:
            c.subtitle = "Tight Slap/Finger Bass Groove, Snappy Horns, Bright Hi-Hats";
            a = { 2.4f, 4.8f, 6.0f, 2.4f, 0.6f, 0.0f, -0.4f, -1.8f, -4.0f };
            c.targetLufs = -9.5f; c.masterGlue = 36.0f; c.masterColor = 34.0f; c.masterWidth = 106.0f;
            break;
        case GenreId::AcousticJazz:
            c.subtitle = "Natural Dynamic Low-End, Intimate Midrange, Silky Air";
            a = { -2.4f, -0.8f, 2.6f, 2.4f, 1.0f, 0.0f, -2.2f, -4.6f, -6.8f };
            c.corridorHalfDb = 3.8f; c.targetLufs = -14.0f; c.masterGlue = 16.0f; c.masterColor = 14.0f; c.masterWidth = 100.0f;
            break;
        case GenreId::AcousticFolk:
            c.subtitle = "Woody Acoustic Guitar & Voice, Rolled Sub, Airy Detail";
            a = { -3.2f, -1.4f, 2.2f, 2.8f, 1.2f, 0.0f, -1.6f, -3.8f, -6.2f };
            c.corridorHalfDb = 3.8f; c.targetLufs = -13.5f; c.masterGlue = 18.0f; c.masterColor = 18.0f; c.masterWidth = 102.0f;
            break;

        // --- LO-FI & CINEMATIC ---
        case GenreId::LoFiIndie:
            c.subtitle = "Warm Rolled-Off Highs, Cozy Low-Mid Body, Vintage Tape Glue";
            a = { 2.8f, 4.2f, 5.6f, 3.4f, 1.6f, 0.0f, -3.2f, -6.8f, -10.8f };
            c.corridorHalfDb = 3.6f; c.targetLufs = -11.5f; c.masterGlue = 36.0f; c.masterColor = 48.0f; c.masterWidth = 98.0f;
            break;
        case GenreId::Cinematic:
            c.subtitle = "Deep Sub Weight, Wide Concert Hall Depth, Dynamic Air";
            a = { 5.8f, 6.4f, 4.8f, 2.0f, 0.6f, 0.0f, -2.0f, -3.6f, -5.2f };
            c.corridorHalfDb = 4.0f; c.targetLufs = -14.0f; c.masterGlue = 18.0f; c.masterColor = 15.0f; c.masterWidth = 115.0f;
            break;
    }

    constexpr std::array<float, 9> anchorsF { 31.5f, 50.0f, 90.0f, 200.0f, 500.0f, 1000.0f, 2500.0f, 6300.0f, 12500.0f };

    for (int i = 0; i < kSpecBands; ++i)
    {
        const float lf = std::log2(kBandCentersHz[static_cast<size_t>(i)]);
        if (lf <= std::log2(anchorsF[0]))
        {
            c.centerDb[static_cast<size_t>(i)] = a[0] - 2.2f * (std::log2(anchorsF[0]) - lf);
        }
        else if (lf >= std::log2(anchorsF[8]))
        {
            c.centerDb[static_cast<size_t>(i)] = a[8] - 3.2f * (lf - std::log2(anchorsF[8]));
        }
        else
        {
            int seg = 0;
            for (int k = 0; k < 8; ++k)
                if (lf >= std::log2(anchorsF[static_cast<size_t>(k)])) seg = k;
            const float x0 = std::log2(anchorsF[static_cast<size_t>(seg)]);
            const float x1 = std::log2(anchorsF[static_cast<size_t>(seg + 1)]);
            const float t  = std::clamp((lf - x0) / std::max(1.0e-5f, x1 - x0), 0.0f, 1.0f);
            const float s  = 0.5f - 0.5f * std::cos(t * 3.14159265f);
            c.centerDb[static_cast<size_t>(i)] = a[static_cast<size_t>(seg)]
                + s * (a[static_cast<size_t>(seg + 1)] - a[static_cast<size_t>(seg)]);
        }
    }
    return c;
}

// Canonical 2.5D Mix Stage & Strip Template per Role + Genre/Sub-Genre
// Grounded in classic 3D soundstage mixing theory & commercial sub-genre panning/depth charts:
// - Universal Anchor Rule: Kick, Sub/Bass, Lead Vocal, and Main Snare ALWAYS stay DEAD CENTER (pan = 0%) for mono punch.
inline RoleStageTemplate getRoleStageTemplate(GenreId g, TrackRole role, int instanceOrdinal = 0) noexcept
{
    RoleStageTemplate t {};
    t.pan = 0.0f; t.depth = 28.0f; t.widthPct = 100.0f; t.gainOffsetDb = 0.0f;
    t.hpfHz = 30.0f; t.lpfHz = 20000.0f;
    t.eqLowGain = 0.0f; t.eqLmfGain = 0.0f; t.eqHmfGain = 0.0f; t.eqHighGain = 0.0f;
    t.compStyle = CompStyle::Punch; t.compThresh = -16.0f; t.compRatio = 3.0f; t.transientPunch = 0.0f;
    t.satOn = false; t.satModel = SatModel::Tape; t.satDrive = 18.0f;
    t.monoMakerHz = 100.0f; t.reverbSend = 4.0f; t.delaySend = 0.0f;
    t.sculptAmt = 38.0f; t.densityAmt = 22.0f; t.clipperAmt = 18.0f;

    const float sideSign = (instanceOrdinal % 2 == 0) ? -1.0f : 1.0f;

    switch (role)
    {
        case TrackRole::Vocal: // Modern forward vocal: crisp Sculpt, Density upward lift, subtle Tube sheen, clean dry-first space!
            t.pan = 0.0f; t.depth = 4.0f; t.widthPct = 100.0f; t.gainOffsetDb = 2.0f;
            t.hpfHz = 85.0f; t.eqLmfGain = -0.8f; t.eqHmfGain = 0.8f; t.eqHighGain = 1.2f;
            t.compStyle = CompStyle::Opto; t.compThresh = -18.0f; t.compRatio = 2.8f; t.transientPunch = 4.0f;
            t.satOn = true; t.satModel = SatModel::Tube; t.satDrive = 12.0f;
            t.monoMakerHz = 140.0f; t.reverbSend = 4.0f; t.delaySend = 5.0f;
            t.sculptAmt = 48.0f; t.densityAmt = 38.0f; t.clipperAmt = 20.0f;
            break;
        case TrackRole::Kick: // Punchy dead-center kick: Sculpt + Multiband Clipper punch + 0% reverb!
            t.pan = 0.0f; t.depth = 16.0f; t.widthPct = 95.0f; t.gainOffsetDb = 1.2f;
            t.hpfHz = 26.0f; t.eqLowGain = 0.8f; t.eqLmfGain = -1.2f; t.eqHmfGain = 0.8f;
            t.compStyle = CompStyle::Punch; t.compThresh = -16.0f; t.compRatio = 3.0f; t.transientPunch = 18.0f;
            t.satOn = true; t.satModel = SatModel::Tape; t.satDrive = 14.0f;
            t.monoMakerHz = 200.0f; t.reverbSend = 0.0f;
            t.sculptAmt = 44.0f; t.densityAmt = 12.0f; t.clipperAmt = 42.0f;
            break;
        case TrackRole::Snare: // Snappy commercial snare: Sculpt + Transient + Clipper crack!
            t.pan = 0.0f; t.depth = 24.0f; t.widthPct = 100.0f; t.gainOffsetDb = 0.6f;
            t.hpfHz = 80.0f; t.eqLowGain = 0.2f; t.eqLmfGain = -0.8f; t.eqHmfGain = 1.0f; t.eqHighGain = 0.8f;
            t.compStyle = CompStyle::Punch; t.compThresh = -16.0f; t.compRatio = 3.0f; t.transientPunch = 22.0f;
            t.satOn = true; t.satModel = SatModel::Tape; t.satDrive = 14.0f;
            t.monoMakerHz = 140.0f; t.reverbSend = 6.0f;
            t.sculptAmt = 42.0f; t.densityAmt = 18.0f; t.clipperAmt = 45.0f;
            break;
        case TrackRole::Bass: // Thick consistent bass: Density locks every note + Sculpt + 3-band Tube Exciter!
            t.pan = 0.0f; t.depth = 34.0f; t.widthPct = 92.0f; t.gainOffsetDb = 0.4f;
            t.hpfHz = 28.0f; t.lpfHz = 9500.0f; t.eqLowGain = 0.8f; t.eqLmfGain = -0.6f; t.eqHmfGain = 0.5f;
            t.compStyle = CompStyle::Tight; t.compThresh = -18.0f; t.compRatio = 3.6f; t.transientPunch = 0.0f;
            t.satOn = true; t.satModel = SatModel::Tube; t.satDrive = 18.0f;
            t.monoMakerHz = 190.0f; t.reverbSend = 0.0f;
            t.sculptAmt = 45.0f; t.densityAmt = 40.0f; t.clipperAmt = 28.0f;
            break;
        case TrackRole::Drums: // Punchy kit bus/overheads: Clipper + Console Exciter + Sculpt!
            t.pan = 0.0f; t.depth = 40.0f; t.widthPct = 132.0f; t.gainOffsetDb = -0.8f;
            t.hpfHz = 50.0f; t.eqLmfGain = -0.8f; t.eqHighGain = 1.0f;
            t.compStyle = CompStyle::Punch; t.compThresh = -18.0f; t.compRatio = 2.5f; t.transientPunch = 12.0f;
            t.satOn = true; t.satModel = SatModel::Console; t.satDrive = 14.0f;
            t.monoMakerHz = 120.0f; t.reverbSend = 5.0f;
            t.sculptAmt = 38.0f; t.densityAmt = 24.0f; t.clipperAmt = 36.0f;
            break;
        case TrackRole::Guitar: // Clean sculpted L/R guitars (dry-first, razor vocal unmasking!)
            t.pan = sideSign * 58.0f; t.depth = 34.0f; t.widthPct = 115.0f; t.gainOffsetDb = -1.2f;
            t.hpfHz = 95.0f; t.lpfHz = 15500.0f; t.eqLmfGain = -0.8f; t.eqHmfGain = 0.6f;
            t.compStyle = CompStyle::Tight; t.compThresh = -18.0f; t.compRatio = 2.5f;
            t.satOn = true; t.satModel = SatModel::Console; t.satDrive = 14.0f;
            t.monoMakerHz = 130.0f; t.reverbSend = 4.0f; t.delaySend = 3.0f;
            t.sculptAmt = 44.0f; t.densityAmt = 26.0f; t.clipperAmt = 22.0f;
            break;
        case TrackRole::Keys: // Opposite L/R mid-ground cushion
            t.pan = -sideSign * 36.0f; t.depth = 40.0f; t.widthPct = 128.0f; t.gainOffsetDb = -1.4f;
            t.hpfHz = 85.0f; t.eqLmfGain = -0.6f; t.eqHighGain = 0.6f;
            t.compStyle = CompStyle::Opto; t.compThresh = -18.0f; t.compRatio = 2.2f;
            t.monoMakerHz = 130.0f; t.reverbSend = 8.0f; t.delaySend = 4.0f;
            t.sculptAmt = 36.0f; t.densityAmt = 28.0f; t.clipperAmt = 15.0f;
            break;
        case TrackRole::BackVox: // Wide enveloping cushion behind lead vocal
            t.pan = sideSign * 74.0f; t.depth = 50.0f; t.widthPct = 148.0f; t.gainOffsetDb = -2.4f;
            t.hpfHz = 135.0f; t.lpfHz = 15500.0f; t.eqLmfGain = -1.2f; t.eqHighGain = 0.8f;
            t.compStyle = CompStyle::Opto; t.compThresh = -20.0f; t.compRatio = 3.5f;
            t.monoMakerHz = 150.0f; t.reverbSend = 14.0f; t.delaySend = 6.0f;
            t.sculptAmt = 40.0f; t.densityAmt = 34.0f; t.clipperAmt = 14.0f;
            break;
        case TrackRole::Pads: // Ultra-wide enveloping background
            t.pan = -sideSign * 20.0f; t.depth = 72.0f; t.widthPct = 172.0f; t.gainOffsetDb = -3.4f;
            t.hpfHz = 130.0f; t.lpfHz = 15500.0f; t.eqLmfGain = -1.0f;
            t.compStyle = CompStyle::Opto; t.compThresh = -20.0f; t.compRatio = 2.0f; t.transientPunch = -10.0f;
            t.monoMakerHz = 150.0f; t.reverbSend = 18.0f; t.delaySend = 8.0f;
            t.sculptAmt = 34.0f; t.densityAmt = 24.0f; t.clipperAmt = 10.0f;
            break;
        case TrackRole::Fx: // Wide ear-candy & sweeps far back
            t.pan = sideSign * 80.0f; t.depth = 80.0f; t.widthPct = 175.0f; t.gainOffsetDb = -4.2f;
            t.hpfHz = 160.0f; t.compStyle = CompStyle::Opto; t.compThresh = -18.0f; t.compRatio = 2.0f;
            t.reverbSend = 24.0f; t.delaySend = 14.0f;
            t.sculptAmt = 28.0f; t.densityAmt = 16.0f; t.clipperAmt = 16.0f;
            break;
        case TrackRole::Auto:
        default:
            break;
    }

    // Genre & Sub-Genre authentic soundstage choreography (3D soundstage + commercial sub-genre mixing charts)
    switch (g)
    {
        case GenreId::ModernPop:
            if (role == TrackRole::Vocal)   { t.depth = 3.0f; t.reverbSend = 12.0f; t.delaySend = 16.0f; }
            if (role == TrackRole::BackVox) { t.pan = sideSign * 78.0f; t.widthPct = 165.0f; }
            if (role == TrackRole::Pads)    { t.widthPct = 190.0f; t.depth = 80.0f; }
            break;

        case GenreId::Synthwave: // Wide analog arps/chorus pads, 80s gated snare reverb
            if (role == TrackRole::Snare)   { t.depth = 20.0f; t.reverbSend = 42.0f; t.transientPunch = 28.0f; }
            if (role == TrackRole::Bass)    { t.depth = 26.0f; t.satDrive = 30.0f; t.monoMakerHz = 180.0f; }
            if (role == TrackRole::Keys)    { t.pan = sideSign * 76.0f; t.widthPct = 175.0f; t.depth = 48.0f; t.reverbSend = 38.0f; t.delaySend = 28.0f; }
            if (role == TrackRole::Pads)    { t.widthPct = 195.0f; t.depth = 82.0f; t.reverbSend = 58.0f; }
            if (role == TrackRole::Guitar)  { t.pan = -sideSign * 74.0f; t.widthPct = 155.0f; t.reverbSend = 32.0f; }
            break;

        case GenreId::Hyperpop: // Extreme front-wall punch, ultra-wide synths & FX
            if (role == TrackRole::Vocal)   { t.depth = 2.0f; t.eqHighGain += 2.0f; t.compRatio = 5.5f; t.reverbSend = 10.0f; }
            if (role == TrackRole::Kick)    { t.depth = 6.0f; t.satDrive = 42.0f; t.transientPunch = 42.0f; }
            if (role == TrackRole::Bass)    { t.depth = 14.0f; t.satDrive = 45.0f; t.monoMakerHz = 210.0f; }
            if (role == TrackRole::Keys)    { t.pan = sideSign * 84.0f; t.widthPct = 190.0f; t.depth = 24.0f; }
            if (role == TrackRole::Fx)      { t.pan = sideSign * 96.0f; t.widthPct = 198.0f; t.depth = 64.0f; }
            break;

        case GenreId::KPopDance: // Surgical vocal pocket, ultra-wide hook layers, tight club punch
            if (role == TrackRole::Vocal)   { t.depth = 2.0f; t.eqHighGain += 1.4f; t.reverbSend = 12.0f; t.delaySend = 18.0f; }
            if (role == TrackRole::Kick)    { t.depth = 10.0f; t.transientPunch = 32.0f; t.monoMakerHz = 220.0f; }
            if (role == TrackRole::BackVox) { t.pan = sideSign * 86.0f; t.widthPct = 178.0f; t.depth = 42.0f; }
            if (role == TrackRole::Keys)    { t.pan = -sideSign * 62.0f; t.widthPct = 165.0f; t.depth = 38.0f; }
            if (role == TrackRole::Pads)    { t.widthPct = 192.0f; t.depth = 76.0f; }
            break;

        case GenreId::HipHopTrap: // Bone-dry upfront vocal & 808, sparse wide bells/pads
            if (role == TrackRole::Vocal)   { t.depth = 3.0f; t.eqHighGain += 1.0f; t.reverbSend = 10.0f; t.delaySend = 20.0f; }
            if (role == TrackRole::Kick)    { t.depth = 12.0f; t.eqLowGain += 1.6f; t.monoMakerHz = 240.0f; }
            if (role == TrackRole::Bass)    { t.depth = 22.0f; t.eqLowGain += 2.0f; t.eqLmfGain = -2.2f; t.monoMakerHz = 220.0f; }
            if (role == TrackRole::Snare)   { t.depth = 16.0f; t.reverbSend = 8.0f; }
            if (role == TrackRole::Drums)   { t.pan = 30.0f; t.depth = 28.0f; t.eqHighGain += 1.2f; }
            if (role == TrackRole::Keys)    { t.pan = -sideSign * 52.0f; t.widthPct = 162.0f; t.depth = 54.0f; }
            if (role == TrackRole::BackVox) { t.pan = sideSign * 82.0f; t.depth = 60.0f; }
            break;

        case GenreId::BoomBap: // Raw, intimate, dry hardware front-stage, warm vinyl saturation
            t.satOn = true; t.satModel = SatModel::Tape; t.satDrive = std::max(t.satDrive, 30.0f);
            t.lpfHz = std::min(t.lpfHz, 14500.0f);
            if (role == TrackRole::Vocal)   { t.depth = 4.0f; t.reverbSend = 6.0f; t.delaySend = 8.0f; }
            if (role == TrackRole::Kick)    { t.depth = 10.0f; t.eqLowGain += 1.8f; t.transientPunch = 30.0f; t.reverbSend = 0.0f; }
            if (role == TrackRole::Snare)   { t.depth = 14.0f; t.transientPunch = 30.0f; t.reverbSend = 10.0f; }
            if (role == TrackRole::Bass)    { t.depth = 24.0f; t.lpfHz = 3800.0f; t.monoMakerHz = 200.0f; }
            if (role == TrackRole::Drums)   { t.pan = 24.0f; t.widthPct = 110.0f; t.depth = 26.0f; t.reverbSend = 8.0f; }
            if (role == TrackRole::Keys)    { t.pan = -sideSign * 30.0f; t.widthPct = 115.0f; t.depth = 34.0f; t.reverbSend = 14.0f; }
            break;

        case GenreId::UkDrill: // Sliding mono 808 + razor kick, dark ominous wide strings/hats
            if (role == TrackRole::Vocal)   { t.depth = 2.0f; t.compRatio = 4.5f; t.reverbSend = 8.0f; t.delaySend = 16.0f; }
            if (role == TrackRole::Kick)    { t.depth = 8.0f; t.transientPunch = 36.0f; t.monoMakerHz = 240.0f; }
            if (role == TrackRole::Bass)    { t.depth = 18.0f; t.eqLowGain += 2.4f; t.satDrive = 34.0f; t.monoMakerHz = 220.0f; }
            if (role == TrackRole::Drums)   { t.pan = 38.0f; t.widthPct = 155.0f; t.depth = 22.0f; t.eqHighGain += 1.8f; }
            if (role == TrackRole::Pads)    { t.widthPct = 185.0f; t.depth = 78.0f; t.reverbSend = 56.0f; }
            break;

        case GenreId::RnbNeoSoul: // Intimate silky lead vocal, lush wide BGV stacks & warm e-piano
            if (role == TrackRole::Vocal)   { t.depth = 3.0f; t.eqHighGain += 1.8f; t.reverbSend = 20.0f; t.delaySend = 16.0f; }
            if (role == TrackRole::Bass)    { t.depth = 26.0f; t.eqLowGain += 1.4f; t.lpfHz = 4500.0f; }
            if (role == TrackRole::BackVox) { t.pan = sideSign * 80.0f; t.widthPct = 172.0f; t.depth = 48.0f; t.reverbSend = 44.0f; }
            if (role == TrackRole::Keys)    { t.pan = -sideSign * 44.0f; t.widthPct = 150.0f; t.depth = 40.0f; t.reverbSend = 32.0f; }
            if (role == TrackRole::Pads)    { t.widthPct = 188.0f; t.depth = 74.0f; t.reverbSend = 52.0f; }
            break;

        case GenreId::ReggaetonAfro: // Upfront dembow kick/sub, rhythmic percussion width, dry hook vocal
            if (role == TrackRole::Vocal)   { t.depth = 3.0f; t.reverbSend = 14.0f; t.delaySend = 22.0f; }
            if (role == TrackRole::Kick)    { t.depth = 10.0f; t.eqLowGain += 2.0f; t.monoMakerHz = 220.0f; }
            if (role == TrackRole::Bass)    { t.depth = 22.0f; t.eqLowGain += 1.6f; t.monoMakerHz = 210.0f; }
            if (role == TrackRole::Drums)   { t.pan = sideSign * 36.0f; t.widthPct = 148.0f; t.depth = 28.0f; }
            if (role == TrackRole::Guitar)  { t.pan = -sideSign * 48.0f; t.depth = 38.0f; t.reverbSend = 20.0f; }
            break;

        case GenreId::EdmClub:
            if (role == TrackRole::Kick)    { t.depth = 6.0f; t.transientPunch = 36.0f; t.eqLowGain += 1.6f; }
            if (role == TrackRole::Bass)    { t.depth = 18.0f; t.monoMakerHz = 210.0f; t.eqLowGain += 1.5f; }
            if (role == TrackRole::Keys)    { t.pan = -sideSign * 34.0f; t.widthPct = 175.0f; t.depth = 30.0f; }
            if (role == TrackRole::Pads)    { t.widthPct = 198.0f; t.depth = 68.0f; }
            if (role == TrackRole::Fx)      { t.pan = sideSign * 90.0f; t.depth = 82.0f; }
            break;

        case GenreId::TechHouse: // Dry club groove, tight mono low-end, micro-panned perc & wide stabs
            if (role == TrackRole::Kick)    { t.depth = 6.0f; t.transientPunch = 34.0f; t.monoMakerHz = 240.0f; t.reverbSend = 0.0f; }
            if (role == TrackRole::Bass)    { t.depth = 14.0f; t.monoMakerHz = 220.0f; t.reverbSend = 0.0f; }
            if (role == TrackRole::Snare)   { t.depth = 14.0f; t.reverbSend = 10.0f; }
            if (role == TrackRole::Drums)   { t.pan = sideSign * 32.0f; t.widthPct = 138.0f; t.depth = 24.0f; t.reverbSend = 8.0f; }
            if (role == TrackRole::Keys)    { t.pan = -sideSign * 78.0f; t.widthPct = 172.0f; t.depth = 34.0f; t.reverbSend = 18.0f; }
            break;

        case GenreId::TechnoPeak: // Industrial front-wall kick/rumble, hypnotic dark reverb space
            if (role == TrackRole::Kick)    { t.depth = 4.0f; t.eqLowGain += 2.2f; t.satDrive = 36.0f; t.monoMakerHz = 240.0f; }
            if (role == TrackRole::Bass)    { t.depth = 16.0f; t.eqLowGain += 2.0f; t.monoMakerHz = 220.0f; }
            if (role == TrackRole::Drums)   { t.widthPct = 162.0f; t.depth = 22.0f; t.eqHighGain += 2.0f; t.satDrive = 32.0f; }
            if (role == TrackRole::Pads)    { t.widthPct = 195.0f; t.depth = 84.0f; t.reverbSend = 62.0f; }
            break;

        case GenreId::DrumAndBass: // Fast upfront breaks/sub + huge cavernous atmospheric pads
            if (role == TrackRole::Kick)    { t.depth = 8.0f; t.transientPunch = 36.0f; t.monoMakerHz = 220.0f; }
            if (role == TrackRole::Snare)   { t.depth = 12.0f; t.transientPunch = 38.0f; t.reverbSend = 12.0f; }
            if (role == TrackRole::Bass)    { t.depth = 16.0f; t.widthPct = 125.0f; t.monoMakerHz = 180.0f; t.satDrive = 32.0f; } // Mono sub + wide Reese mids!
            if (role == TrackRole::Drums)   { t.widthPct = 168.0f; t.depth = 22.0f; t.eqHighGain += 1.6f; }
            if (role == TrackRole::Pads)    { t.widthPct = 198.0f; t.depth = 86.0f; t.reverbSend = 66.0f; t.delaySend = 36.0f; }
            break;

        case GenreId::DubstepBass: // Massive center sub + hyper-wide screeching bass/synths + punchy snare
            if (role == TrackRole::Kick)    { t.depth = 6.0f; t.transientPunch = 40.0f; t.monoMakerHz = 240.0f; }
            if (role == TrackRole::Snare)   { t.depth = 10.0f; t.transientPunch = 42.0f; t.reverbSend = 16.0f; }
            if (role == TrackRole::Bass)    { t.depth = 14.0f; t.widthPct = 145.0f; t.monoMakerHz = 190.0f; t.satDrive = 42.0f; }
            if (role == TrackRole::Keys)    { t.pan = sideSign * 82.0f; t.widthPct = 192.0f; t.depth = 26.0f; }
            if (role == TrackRole::Fx)      { t.pan = sideSign * 95.0f; t.widthPct = 198.0f; t.depth = 74.0f; }
            break;

        case GenreId::TranceProg: // Lush stereo horizon, wide arps & supersaws, rolling sub
            if (role == TrackRole::Kick)    { t.depth = 8.0f; t.transientPunch = 30.0f; t.monoMakerHz = 220.0f; }
            if (role == TrackRole::Bass)    { t.depth = 20.0f; t.monoMakerHz = 200.0f; }
            if (role == TrackRole::Keys)    { t.pan = sideSign * 64.0f; t.widthPct = 184.0f; t.depth = 44.0f; t.reverbSend = 42.0f; t.delaySend = 34.0f; }
            if (role == TrackRole::Pads)    { t.widthPct = 200.0f; t.depth = 84.0f; t.reverbSend = 64.0f; }
            break;

        case GenreId::RockLive:
            if (role == TrackRole::Guitar)  { t.pan = sideSign * 94.0f; t.depth = 26.0f; t.widthPct = 115.0f; t.satDrive += 14.0f; t.reverbSend = 10.0f; }
            if (role == TrackRole::Drums)   { t.widthPct = 160.0f; t.depth = 34.0f; t.reverbSend = 24.0f; }
            if (role == TrackRole::BackVox) { t.pan = sideSign * 72.0f; t.depth = 48.0f; t.lpfHz = 11000.0f; }
            break;

        case GenreId::IndieAltRock: // Natural roomier guitars, warm tape console, slightly recessed vocal
            t.satOn = true; t.satModel = SatModel::Tape;
            if (role == TrackRole::Vocal)   { t.depth = 14.0f; t.reverbSend = 26.0f; t.delaySend = 16.0f; }
            if (role == TrackRole::Guitar)  { t.pan = sideSign * 80.0f; t.depth = 34.0f; t.reverbSend = 28.0f; }
            if (role == TrackRole::Drums)   { t.widthPct = 148.0f; t.depth = 42.0f; t.reverbSend = 30.0f; }
            break;

        case GenreId::MetalTight: // Dry, surgical wall-of-sound clarity
            if (role == TrackRole::Vocal)   { t.depth = 5.0f; t.reverbSend = 8.0f; }
            if (role == TrackRole::Kick)    { t.depth = 10.0f; t.eqHmfGain += 2.2f; t.transientPunch = 38.0f; t.reverbSend = 1.0f; }
            if (role == TrackRole::Snare)   { t.depth = 18.0f; t.transientPunch = 32.0f; t.reverbSend = 10.0f; }
            if (role == TrackRole::Bass)    { t.depth = 28.0f; t.hpfHz = 36.0f; t.satDrive = 34.0f; t.reverbSend = 0.0f; }
            if (role == TrackRole::Guitar)  { t.pan = sideSign * (instanceOrdinal < 2 ? 98.0f : 72.0f); t.depth = 20.0f; t.hpfHz = 115.0f; t.reverbSend = 3.0f; }
            if (role == TrackRole::Drums)   { t.widthPct = 132.0f; t.depth = 46.0f; t.reverbSend = 10.0f; }
            break;

        case GenreId::MetalDjent: // Zero-distance wall: quad hard-L/R guitars, hyper-fast click kick, bone-dry
            if (role == TrackRole::Vocal)   { t.depth = 3.0f; t.compRatio = 5.0f; t.reverbSend = 5.0f; }
            if (role == TrackRole::Kick)    { t.depth = 6.0f; t.eqHmfGain += 3.0f; t.transientPunch = 44.0f; t.reverbSend = 0.0f; }
            if (role == TrackRole::Snare)   { t.depth = 12.0f; t.transientPunch = 38.0f; t.reverbSend = 8.0f; }
            if (role == TrackRole::Bass)    { t.depth = 22.0f; t.hpfHz = 34.0f; t.satDrive = 44.0f; t.reverbSend = 0.0f; }
            if (role == TrackRole::Guitar)  { t.pan = sideSign * 100.0f; t.depth = 14.0f; t.hpfHz = 120.0f; t.eqLmfGain = -2.4f; t.reverbSend = 1.0f; }
            if (role == TrackRole::Drums)   { t.widthPct = 138.0f; t.depth = 36.0f; t.reverbSend = 8.0f; }
            break;

        case GenreId::FunkDisco: // Tight dry rhythm section, opposite-panned rhythm guitars & clavinets/horns
            if (role == TrackRole::Kick)    { t.depth = 12.0f; t.transientPunch = 28.0f; t.reverbSend = 2.0f; }
            if (role == TrackRole::Bass)    { t.depth = 20.0f; t.eqHmfGain += 1.6f; t.compStyle = CompStyle::Punch; t.reverbSend = 0.0f; }
            if (role == TrackRole::Guitar)  { t.pan = sideSign * 66.0f; t.depth = 26.0f; t.hpfHz = 150.0f; t.reverbSend = 12.0f; }
            if (role == TrackRole::Keys)    { t.pan = -sideSign * 58.0f; t.depth = 30.0f; t.reverbSend = 16.0f; }
            if (role == TrackRole::BackVox) { t.pan = sideSign * 76.0f; t.widthPct = 158.0f; t.depth = 44.0f; }
            break;

        case GenreId::AcousticJazz: // Intimate acoustic jazz club stage
            t.compRatio = std::max(1.4f, t.compRatio * 0.58f);
            t.satDrive *= 0.45f;
            if (role == TrackRole::Vocal)   { t.depth = 10.0f; t.reverbSend = 18.0f; }
            if (role == TrackRole::Bass)    { t.depth = 26.0f; t.eqLowGain = 0.5f; t.satDrive = 8.0f; }
            if (role == TrackRole::Drums)   { t.pan = -34.0f; t.depth = 38.0f; t.widthPct = 125.0f; t.reverbSend = 24.0f; }
            if (role == TrackRole::Keys)    { t.pan = 36.0f; t.depth = 36.0f; t.widthPct = 135.0f; t.reverbSend = 24.0f; }
            if (role == TrackRole::Guitar)  { t.pan = -52.0f; t.depth = 40.0f; t.reverbSend = 22.0f; }
            break;

        case GenreId::AcousticFolk: // Warm singer-songwriter stage, delicate dynamics, natural woody space
            t.compRatio = std::max(1.5f, t.compRatio * 0.62f);
            t.satDrive *= 0.55f;
            if (role == TrackRole::Vocal)   { t.depth = 6.0f; t.reverbSend = 22.0f; t.delaySend = 6.0f; }
            if (role == TrackRole::Guitar)  { t.pan = sideSign * 44.0f; t.depth = 22.0f; t.widthPct = 130.0f; t.reverbSend = 26.0f; }
            if (role == TrackRole::Keys)    { t.pan = -sideSign * 38.0f; t.depth = 36.0f; t.reverbSend = 28.0f; }
            if (role == TrackRole::Pads)    { t.widthPct = 165.0f; t.depth = 68.0f; t.reverbSend = 44.0f; }
            break;

        case GenreId::LoFiIndie:
            t.lpfHz = std::min(t.lpfHz, 11500.0f);
            t.satOn = true; t.satModel = SatModel::Tape; t.satDrive = std::max(t.satDrive, 34.0f);
            t.depth = std::min(88.0f, t.depth + 10.0f);
            break;

        case GenreId::Cinematic: // Concert hall seating (Strings L, Low Strings R/Center, Brass/Perc back)
            if (role == TrackRole::Vocal)   { t.depth = 12.0f; t.reverbSend = 26.0f; }
            if (role == TrackRole::Guitar)  { t.pan = -64.0f; t.depth = 38.0f; t.reverbSend = 34.0f; }
            if (role == TrackRole::Keys)    { t.pan = sideSign * 26.0f; t.depth = 46.0f; t.reverbSend = 40.0f; }
            if (role == TrackRole::Drums)   { t.widthPct = 160.0f; t.depth = 66.0f; t.reverbSend = 50.0f; }
            if (role == TrackRole::Pads)    { t.widthPct = 185.0f; t.depth = 84.0f; t.reverbSend = 68.0f; }
            break;
    }

    return t;
}

// Heuristic auto-classification from DAW track name (refined by audio features during Analyze!)
inline TrackRole classifyRoleFromName(const juce::String& name) noexcept
{
    const auto s = name.toLowerCase();
    auto has = [&](std::initializer_list<const char*> words)
    {
        for (auto word : words)
            if (s.contains(juce::String::fromUTF8(word))) return true;
        return false;
    };
    // Short abbreviations must be tokens. "Lead" may qualify many instruments.
    const auto words = juce::StringArray::fromTokens(s, " _-./()[]0123456789", "");
    if (has({ "kick", "kik", "808k", "бочк", "кик" }) || words.contains("bd")) return TrackRole::Kick;
    if (has({ "bass", "808", "бас" }) || words.contains("sub") || s.startsWith("sub")) return TrackRole::Bass;
    if (has({ "snare", "snr", "clap", "снейр", "малый", "клэп" }) || words.contains("rim")) return TrackRole::Snare;
    if (has({ "drum", "hat", "tom", "perc", "cym", "kit", "shaker", "ride", "crash", "барабан", "хэт", "хет", "перкус" })
        || words.contains("oh") || words.contains("hh")) return TrackRole::Drums;
    if (has({ "bgv", "back vox", "backing voc", "back voc", "choir", "adlib", "бэк", "бек вок" })
        || words.contains("bv") || words.contains("dbl") || (has({ "harm", "double", "back" }) && has({ "vox", "voc" })))
        return TrackRole::BackVox;
    if (has({ "vox", "voc", "sing", "voice", "вокал", "голос" }) || words.contains("rap")) return TrackRole::Vocal;
    if (has({ "gtr", "guit", "riff", "гитар" })) return TrackRole::Guitar;
    if (has({ "pad", "string", "atmos", "drone", "ambient", "пэд", "пад", "струн" })) return TrackRole::Pads;
    if (has({ "key", "piano", "synth", "organ", "pluck", "arp", "лид", "синт", "пиан", "клав", "плак" })) return TrackRole::Keys;
    if (has({ "fx", "riser", "sweep", "эффект" })) return TrackRole::Fx;
    if (words.contains("lead")) return TrackRole::Keys;
    return TrackRole::Auto;
}

// Factory preset library (32 presets covering all 24 Genres/Sub-Genres + Workflow/Mastering/Utility!)
struct PresetSpec
{
    const char* name;
    const char* category;
    GenreId genre;
    bool phaseLinear;
    float preRingGuard;
    float unmaskAmt;
    float masterTonalAmt;
    float masterGlue;
    float masterColor;
    float masterWidth;
    float masterDrive;
    float masterCeiling;
};

inline constexpr std::array<PresetSpec, 32> kFactoryPresets {{
    // Pop & Vocal
    { "Pop: Modern Pop",         "Pop",       GenreId::ModernPop,     true,  60.0f, 50.0f, 50.0f, 34.0f, 18.0f, 106.0f, 2.5f, -1.0f },
    { "Pop: Synthwave / Retro",  "Pop",       GenreId::Synthwave,     true,  60.0f, 45.0f, 52.0f, 36.0f, 38.0f, 112.0f, 2.6f, -1.0f },
    { "Pop: Hyperpop / Electro", "Pop",       GenreId::Hyperpop,      true,  55.0f, 65.0f, 60.0f, 48.0f, 30.0f, 114.0f, 4.2f, -0.5f },
    { "Pop: K-Pop / Dance",      "Pop",       GenreId::KPopDance,     true,  60.0f, 60.0f, 58.0f, 40.0f, 16.0f, 110.0f, 3.4f, -0.8f },
    // Hip-Hop, R&B & Urban
    { "Hip-Hop: Trap / 808",     "Hip-Hop",   GenreId::HipHopTrap,    true,  65.0f, 55.0f, 55.0f, 38.0f, 26.0f, 104.0f, 3.2f, -0.8f },
    { "Hip-Hop: Boom Bap",       "Hip-Hop",   GenreId::BoomBap,       true,  65.0f, 45.0f, 50.0f, 42.0f, 46.0f,  98.0f, 2.2f, -1.0f },
    { "Hip-Hop: UK / NY Drill",  "Hip-Hop",   GenreId::UkDrill,       true,  65.0f, 60.0f, 58.0f, 42.0f, 22.0f, 106.0f, 3.4f, -0.8f },
    { "R&B: Modern / Neo-Soul",  "Hip-Hop",   GenreId::RnbNeoSoul,    true,  70.0f, 45.0f, 48.0f, 28.0f, 28.0f, 106.0f, 2.0f, -1.0f },
    { "Urban: Reggaeton / Afro", "Hip-Hop",   GenreId::ReggaetonAfro, true,  65.0f, 55.0f, 55.0f, 38.0f, 22.0f, 105.0f, 3.0f, -0.8f },
    // Electronic / EDM
    { "EDM: Big Room / Club",    "EDM",       GenreId::EdmClub,       true,  60.0f, 60.0f, 60.0f, 44.0f, 22.0f, 112.0f, 4.0f, -0.5f },
    { "EDM: Tech House",         "EDM",       GenreId::TechHouse,     true,  60.0f, 62.0f, 58.0f, 44.0f, 20.0f, 106.0f, 3.8f, -0.6f },
    { "EDM: Peak Techno",        "EDM",       GenreId::TechnoPeak,    true,  55.0f, 65.0f, 62.0f, 48.0f, 32.0f, 108.0f, 4.4f, -0.5f },
    { "EDM: Drum & Bass",        "EDM",       GenreId::DrumAndBass,   true,  60.0f, 64.0f, 60.0f, 44.0f, 24.0f, 110.0f, 3.8f, -0.6f },
    { "EDM: Dubstep / Bass",     "EDM",       GenreId::DubstepBass,   true,  55.0f, 68.0f, 62.0f, 48.0f, 28.0f, 114.0f, 4.5f, -0.5f },
    { "EDM: Trance / Prog",      "EDM",       GenreId::TranceProg,    true,  65.0f, 55.0f, 56.0f, 40.0f, 18.0f, 116.0f, 3.5f, -0.8f },
    // Rock & Metal
    { "Rock: Modern / Live",     "Rock",      GenreId::RockLive,      true,  55.0f, 45.0f, 45.0f, 40.0f, 32.0f, 102.0f, 2.2f, -1.0f },
    { "Rock: Indie / Alt Rock",  "Rock",      GenreId::IndieAltRock,  true,  60.0f, 40.0f, 45.0f, 34.0f, 38.0f, 104.0f, 2.0f, -1.0f },
    { "Metal: Modern Metal",     "Metal",     GenreId::MetalTight,    true,  50.0f, 65.0f, 55.0f, 45.0f, 28.0f, 104.0f, 3.5f, -0.8f },
    { "Metal: Metalcore / Djent","Metal",     GenreId::MetalDjent,    true,  50.0f, 70.0f, 58.0f, 48.0f, 24.0f, 106.0f, 3.8f, -0.6f },
    // Groove, Acoustic & Jazz
    { "Groove: Funk / Nu-Disco", "Acoustic",  GenreId::FunkDisco,     true,  60.0f, 48.0f, 48.0f, 36.0f, 34.0f, 106.0f, 2.2f, -1.0f },
    { "Jazz: Acoustic Club",     "Acoustic",  GenreId::AcousticJazz,  true,  70.0f, 25.0f, 30.0f, 16.0f, 14.0f, 100.0f, 0.8f, -1.5f },
    { "Acoustic: Folk / Singer", "Acoustic",  GenreId::AcousticFolk,  true,  72.0f, 28.0f, 34.0f, 18.0f, 18.0f, 102.0f, 1.0f, -1.5f },
    // Lo-Fi & Cinematic
    { "Lo-Fi: Chillhop / Tape",  "Cinematic", GenreId::LoFiIndie,     true,  65.0f, 35.0f, 50.0f, 36.0f, 52.0f,  98.0f, 2.0f, -1.0f },
    { "Cinematic: Orchestral",   "Cinematic", GenreId::Cinematic,     true,  75.0f, 35.0f, 35.0f, 18.0f, 16.0f, 116.0f, 1.0f, -1.5f },
    // Workflow, Mixing & Mastering
    { "Zero-Lat Live Mixing",    "Workflow",  GenreId::ModernPop,     false, 60.0f, 45.0f, 40.0f, 28.0f, 16.0f, 102.0f, 1.8f, -1.0f },
    { "Phase-Linear Master",     "Mastering", GenreId::ModernPop,     true,  70.0f, 40.0f, 65.0f, 30.0f, 15.0f, 104.0f, 2.8f, -1.0f },
    { "Vocal Pocket Unmask",     "Mixing",    GenreId::ModernPop,     true,  60.0f, 75.0f, 45.0f, 30.0f, 18.0f, 104.0f, 2.0f, -1.0f },
    { "Punchy Drum & Bass Bus",  "Mixing",    GenreId::DrumAndBass,   true,  65.0f, 60.0f, 45.0f, 42.0f, 28.0f, 100.0f, 2.5f, -1.0f },
    { "Analog Console Warmth",   "Mastering", GenreId::RockLive,      true,  60.0f, 35.0f, 35.0f, 36.0f, 48.0f, 102.0f, 1.5f, -1.0f },
    { "Transparent Reference",   "Mastering", GenreId::ModernPop,     true,  80.0f, 30.0f, 75.0f, 20.0f,  8.0f, 100.0f, 1.5f, -1.0f },
    { "Streaming -14 LUFS",      "Mastering", GenreId::ModernPop,     true,  65.0f, 45.0f, 45.0f, 24.0f, 14.0f, 104.0f, 1.2f, -1.0f },
    { "Init Clean Console",      "Utility",   GenreId::ModernPop,     true,  60.0f,  0.0f,  0.0f,  0.0f,  0.0f, 100.0f, 0.0f, -1.0f }
}};

inline void applyFactoryPreset(juce::AudioProcessorValueTreeState& apvts, int index)
{
    const int idx = std::clamp(index, 0, static_cast<int>(kFactoryPresets.size()) - 1);
    const auto& pr = kFactoryPresets[static_cast<size_t>(idx)];
    auto set = [&](const char* id, float val) {
        if (auto* p = apvts.getParameter(id))
            p->setValueNotifyingHost(p->convertTo0to1(val));
    };
    set(params::kGenre,           static_cast<float>(static_cast<int>(pr.genre)));
    set(params::kPhaseLinearMode, pr.phaseLinear ? 1.0f : 0.0f);
    set(params::kPreRingGuard,    pr.preRingGuard);
    set(params::kUnmaskAmount,    pr.unmaskAmt);
    set(params::kMasterTonalAmt,  pr.masterTonalAmt);
    set(params::kMasterGlue,      pr.masterGlue);
    set(params::kMasterColor,     pr.masterColor);
    set(params::kMasterWidth,     pr.masterWidth);
    set(params::kMasterDrive,     pr.masterDrive);
    set(params::kMasterCeiling,   pr.masterCeiling);
}
} // namespace NMix

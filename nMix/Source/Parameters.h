#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>

namespace NMix
{
enum class InstanceRole : int
{
    Track  = 0,
    Master = 1
};

enum class TrackRole : int
{
    Auto    = 0,
    Kick    = 1,
    Bass    = 2,
    Snare   = 3,
    Drums   = 4,
    Vocal   = 5,
    BackVox = 6,
    Guitar  = 7,
    Keys    = 8,
    Pads    = 9,
    Fx      = 10
};

inline constexpr int kNumTrackRoles = 11;

inline const char* trackRoleName(TrackRole r) noexcept
{
    static constexpr std::array<const char*, kNumTrackRoles> kNames {
        "AUTO", "KICK", "BASS", "SNARE", "DRUMS", "VOCAL", "BACK VOX", "GUITAR", "KEYS", "PADS", "FX"
    };
    const int idx = std::clamp(static_cast<int>(r), 0, kNumTrackRoles - 1);
    return kNames[static_cast<size_t>(idx)];
}

inline int trackRolePriority(TrackRole r) noexcept
{
    switch (r)
    {
        case TrackRole::Vocal:   return 10;
        case TrackRole::Kick:    return 9;
        case TrackRole::Snare:   return 8;
        case TrackRole::Bass:    return 7;
        case TrackRole::Drums:   return 6;
        case TrackRole::Guitar:  return 5;
        case TrackRole::Keys:    return 4;
        case TrackRole::BackVox: return 3;
        case TrackRole::Pads:    return 2;
        case TrackRole::Fx:      return 1;
        default:                 return 4;
    }
}

enum class GenreId : int
{
    // Original 8 preserved at exact indices 0..7 for 100% session/preset compatibility
    ModernPop     = 0,
    HipHopTrap    = 1,
    RockLive      = 2,
    EdmClub       = 3,
    AcousticJazz  = 4,
    MetalTight    = 5,
    LoFiIndie     = 6,
    Cinematic     = 7,
    // Expanded Sub-Genres (8..23)
    Synthwave     = 8,
    Hyperpop      = 9,
    KPopDance     = 10,
    BoomBap       = 11,
    UkDrill       = 12,
    RnbNeoSoul    = 13,
    ReggaetonAfro = 14,
    TechHouse     = 15,
    TechnoPeak    = 16,
    DrumAndBass   = 17,
    DubstepBass   = 18,
    TranceProg    = 19,
    IndieAltRock  = 20,
    MetalDjent    = 21,
    FunkDisco     = 22,
    AcousticFolk  = 23
};

inline constexpr int kNumGenres = 24;

inline const char* genreName(GenreId g) noexcept
{
    static constexpr std::array<const char*, kNumGenres> kNames {
        "Pop: Modern Pop",
        "Hip-Hop: Trap / 808",
        "Rock: Modern / Live",
        "EDM: Big Room / Club",
        "Jazz: Acoustic Club",
        "Metal: Modern Metal",
        "Lo-Fi: Chillhop / Tape",
        "Cinematic: Orchestral",
        "Pop: Synthwave / Retro",
        "Pop: Hyperpop / Electro",
        "Pop: K-Pop / Dance",
        "Hip-Hop: Boom Bap",
        "Hip-Hop: UK / NY Drill",
        "R&B: Modern / Neo-Soul",
        "Urban: Reggaeton / Afro",
        "EDM: Tech House",
        "EDM: Peak Techno",
        "EDM: Drum & Bass",
        "EDM: Dubstep / Bass",
        "EDM: Trance / Prog",
        "Rock: Indie / Alt Rock",
        "Metal: Metalcore / Djent",
        "Groove: Funk / Nu-Disco",
        "Acoustic: Folk / Singer"
    };
    const int idx = std::clamp(static_cast<int>(g), 0, kNumGenres - 1);
    return kNames[static_cast<size_t>(idx)];
}

inline const char* genreCategory(GenreId g) noexcept
{
    switch (g)
    {
        case GenreId::ModernPop:
        case GenreId::Synthwave:
        case GenreId::Hyperpop:
        case GenreId::KPopDance:     return "POP & VOCAL";
        case GenreId::HipHopTrap:
        case GenreId::BoomBap:
        case GenreId::UkDrill:
        case GenreId::RnbNeoSoul:
        case GenreId::ReggaetonAfro: return "HIP-HOP, R&B & URBAN";
        case GenreId::EdmClub:
        case GenreId::TechHouse:
        case GenreId::TechnoPeak:
        case GenreId::DrumAndBass:
        case GenreId::DubstepBass:
        case GenreId::TranceProg:    return "ELECTRONIC / EDM";
        case GenreId::RockLive:
        case GenreId::IndieAltRock:
        case GenreId::MetalTight:
        case GenreId::MetalDjent:    return "ROCK & METAL";
        case GenreId::FunkDisco:
        case GenreId::AcousticJazz:
        case GenreId::AcousticFolk:  return "GROOVE, JAZZ & ACOUSTIC";
        case GenreId::LoFiIndie:
        case GenreId::Cinematic:     return "LO-FI & CINEMATIC";
    }
    return "POP & VOCAL";
}

inline juce::StringArray makeGenreChoices()
{
    juce::StringArray arr;
    for (int i = 0; i < kNumGenres; ++i)
        arr.add(genreName(static_cast<GenreId>(i)));
    return arr;
}

enum class CompStyle : int
{
    Punch = 0,
    Opto  = 1,
    Tight = 2
};

enum class SatModel : int
{
    Tape    = 0,
    Tube    = 1,
    Console = 2
};

namespace params
{
// Instance / Console role
inline constexpr const char* kPower           = "power";
inline constexpr const char* kInstanceRole    = "instanceRole";
inline constexpr const char* kTrackRole       = "trackRole";
inline constexpr const char* kGenre           = "genre";
inline constexpr const char* kPhaseLinearMode = "phaseLinearMode";
inline constexpr const char* kPreRingGuard    = "preRingGuard";

// Track 2.5D Stage
inline constexpr const char* kPan             = "pan";
inline constexpr const char* kDepth           = "depth";
inline constexpr const char* kGainDb          = "gainDb";
inline constexpr const char* kWidthPct        = "widthPct";
inline constexpr const char* kSolo            = "solo";
inline constexpr const char* kMute            = "mute";

// Module 1: Align
inline constexpr const char* kAlignOn         = "alignOn";
inline constexpr const char* kAlignDelayMs    = "alignDelayMs";
inline constexpr const char* kAlignInvert     = "alignInvert";
inline constexpr const char* kAlignPhaseDeg   = "alignPhaseDeg";
inline constexpr const char* kAlignPhaseFreq  = "alignPhaseFreq";

// Module 2: EQ + Anti-Masking
inline constexpr const char* kEqOn            = "eqOn";
inline constexpr const char* kHpfHz           = "hpfHz";
inline constexpr const char* kLpfHz           = "lpfHz";
inline constexpr const char* kEqLowFreq       = "eqLowFreq";
inline constexpr const char* kEqLowGain       = "eqLowGain";
inline constexpr const char* kEqLmfFreq       = "eqLmfFreq";
inline constexpr const char* kEqLmfGain       = "eqLmfGain";
inline constexpr const char* kEqLmfQ          = "eqLmfQ";
inline constexpr const char* kEqHmfFreq       = "eqHmfFreq";
inline constexpr const char* kEqHmfGain       = "eqHmfGain";
inline constexpr const char* kEqHmfQ          = "eqHmfQ";
inline constexpr const char* kEqHighFreq      = "eqHighFreq";
inline constexpr const char* kEqHighGain      = "eqHighGain";
inline constexpr const char* kUnmaskAmount    = "unmaskAmount";
inline constexpr const char* kSculptAmount    = "sculptAmount";

// Module 3: Comp + Density (Upward Comp) + Multiband Clipper + Transient
inline constexpr const char* kCompOn          = "compOn";
inline constexpr const char* kCompStyle       = "compStyle";
inline constexpr const char* kCompThresh      = "compThresh";
inline constexpr const char* kCompRatio       = "compRatio";
inline constexpr const char* kCompAttack      = "compAttack";
inline constexpr const char* kCompRelease     = "compRelease";
inline constexpr const char* kTransientPunch  = "transientPunch";
inline constexpr const char* kDensityAmount   = "densityAmount";
inline constexpr const char* kClipperAmount   = "clipperAmount";

// Module 4: Saturation
inline constexpr const char* kSatOn           = "satOn";
inline constexpr const char* kSatModel        = "satModel";
inline constexpr const char* kSatDrive        = "satDrive";
inline constexpr const char* kSatTone         = "satTone";

// Module 5: Width & Mono-Maker
inline constexpr const char* kWidthOn         = "widthOn";
inline constexpr const char* kMonoMakerHz     = "monoMakerHz";

// Module 6: Space (Reverb & Delay coupled with Depth)
inline constexpr const char* kSpaceOn         = "spaceOn";
inline constexpr const char* kReverbSend      = "reverbSend";
inline constexpr const char* kReverbDecay     = "reverbDecay";
inline constexpr const char* kDelaySend       = "delaySend";
inline constexpr const char* kDelayDiv        = "delayDiv";

// Master Bus Finishing Chain
inline constexpr const char* kMasterTonalAmt  = "masterTonalAmt";
inline constexpr const char* kMasterGlue      = "masterGlue";
inline constexpr const char* kMasterColor     = "masterColor";
inline constexpr const char* kMasterWidth     = "masterWidth";
inline constexpr const char* kMasterDrive     = "masterDrive";
inline constexpr const char* kMasterCeiling   = "masterCeiling";

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto add = [&](std::unique_ptr<juce::RangedAudioParameter> param) { p.push_back(std::move(param)); };

    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kPower, 1), "Power", true));
    add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kInstanceRole, 1), "Instance Role",
                                                     juce::StringArray { "TRACK", "MASTER" }, 0));
    add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kTrackRole, 1), "Track Role",
                                                     juce::StringArray { "AUTO", "KICK", "BASS", "SNARE", "DRUMS", "VOCAL", "BACK VOX", "GUITAR", "KEYS", "PADS", "FX" }, 0));
    add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kGenre, 1), "Genre Target",
                                                     makeGenreChoices(), 0));
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kPhaseLinearMode, 1), "Phase Linear", true));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kPreRingGuard, 1), "Pre-Ring Guard",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 60.0f));

    // Stage
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kPan, 1), "Pan",
                                                    juce::NormalisableRange<float>(-100.0f, 100.0f, 0.5f), 0.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kDepth, 1), "Stage Depth",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 20.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kGainDb, 1), "Track Gain",
                                                    juce::NormalisableRange<float>(-24.0f, 12.0f, 0.1f), 0.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kWidthPct, 1), "Stereo Width",
                                                    juce::NormalisableRange<float>(0.0f, 200.0f, 1.0f), 100.0f));
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kSolo, 1), "Solo", false));
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kMute, 1), "Mute", false));

    // Align
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kAlignOn, 1), "Align On", true));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kAlignDelayMs, 1), "Align Delay",
                                                    juce::NormalisableRange<float>(-15.0f, 15.0f, 0.01f), 0.0f));
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kAlignInvert, 1), "Polarity Invert", false));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kAlignPhaseDeg, 1), "Phase Rotate",
                                                    juce::NormalisableRange<float>(0.0f, 360.0f, 1.0f), 0.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kAlignPhaseFreq, 1), "Phase Freq",
                                                    juce::NormalisableRange<float>(60.0f, 1200.0f, 1.0f, 0.35f), 220.0f));

    // EQ + Anti-Masking
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kEqOn, 1), "EQ On", true));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kHpfHz, 1), "HPF Freq",
                                                    juce::NormalisableRange<float>(20.0f, 300.0f, 1.0f, 0.40f), 24.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kLpfHz, 1), "LPF Freq",
                                                    juce::NormalisableRange<float>(2500.0f, 20000.0f, 10.0f, 0.40f), 20000.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqLowFreq, 1), "EQ Low Freq",
                                                    juce::NormalisableRange<float>(35.0f, 300.0f, 1.0f, 0.40f), 90.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqLowGain, 1), "EQ Low Gain",
                                                    juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqLmfFreq, 1), "EQ LMF Freq",
                                                    juce::NormalisableRange<float>(120.0f, 1600.0f, 1.0f, 0.40f), 380.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqLmfGain, 1), "EQ LMF Gain",
                                                    juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqLmfQ, 1), "EQ LMF Q",
                                                    juce::NormalisableRange<float>(0.4f, 6.0f, 0.05f, 0.45f), 1.1f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqHmfFreq, 1), "EQ HMF Freq",
                                                    juce::NormalisableRange<float>(800.0f, 7500.0f, 5.0f, 0.40f), 2800.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqHmfGain, 1), "EQ HMF Gain",
                                                    juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqHmfQ, 1), "EQ HMF Q",
                                                    juce::NormalisableRange<float>(0.4f, 6.0f, 0.05f, 0.45f), 1.1f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqHighFreq, 1), "EQ High Freq",
                                                    juce::NormalisableRange<float>(3000.0f, 16000.0f, 10.0f, 0.45f), 8500.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kEqHighGain, 1), "EQ High Gain",
                                                    juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kUnmaskAmount, 1), "Anti-Masking",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 45.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kSculptAmount, 1), "Sculpt",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 0.0f));

    // Comp + Density + Multiband Clipper + Transient
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kCompOn, 1), "Comp On", true));
    add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kCompStyle, 1), "Comp Style",
                                                     juce::StringArray { "PUNCH", "OPTO", "TIGHT" }, 0));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kCompThresh, 1), "Comp Thresh",
                                                    juce::NormalisableRange<float>(-40.0f, 0.0f, 0.1f), -16.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kCompRatio, 1), "Comp Ratio",
                                                    juce::NormalisableRange<float>(1.0f, 12.0f, 0.1f, 0.50f), 3.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kCompAttack, 1), "Comp Attack",
                                                    juce::NormalisableRange<float>(0.5f, 80.0f, 0.1f, 0.40f), 12.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kCompRelease, 1), "Comp Release",
                                                    juce::NormalisableRange<float>(20.0f, 600.0f, 1.0f, 0.45f), 120.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kTransientPunch, 1), "Transient Punch",
                                                    juce::NormalisableRange<float>(-100.0f, 100.0f, 1.0f), 0.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kDensityAmount, 1), "Density",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 0.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kClipperAmount, 1), "Clipper",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 0.0f));

    // Saturation
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kSatOn, 1), "Sat On", false));
    add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kSatModel, 1), "Sat Model",
                                                     juce::StringArray { "TAPE", "TUBE", "CONSOLE" }, 0));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kSatDrive, 1), "Sat Drive",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 22.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kSatTone, 1), "Sat Tone",
                                                    juce::NormalisableRange<float>(-100.0f, 100.0f, 1.0f), 0.0f));

    // Width & Bass Mono
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kWidthOn, 1), "Width On", true));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMonoMakerHz, 1), "Bass Mono",
                                                    juce::NormalisableRange<float>(20.0f, 300.0f, 1.0f, 0.45f), 100.0f));

    // Space (Reverb & Delay)
    add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(kSpaceOn, 1), "Space On", true));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kReverbSend, 1), "Reverb Send",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 12.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kReverbDecay, 1), "Reverb Decay",
                                                    juce::NormalisableRange<float>(0.3f, 3.8f, 0.05f, 0.55f), 1.4f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kDelaySend, 1), "Delay Send",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 0.0f));
    add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(kDelayDiv, 1), "Delay Sync",
                                                     juce::StringArray { "1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2", "1/1" }, 5));

    // Master Bus Finishing Chain
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMasterTonalAmt, 1), "Tonal Match",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 45.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMasterGlue, 1), "Bus Glue",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 30.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMasterColor, 1), "Master Tape",
                                                    juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 20.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMasterWidth, 1), "Master Width",
                                                    juce::NormalisableRange<float>(50.0f, 150.0f, 1.0f), 100.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMasterDrive, 1), "Limiter Drive",
                                                    juce::NormalisableRange<float>(0.0f, 12.0f, 0.1f), 2.0f));
    add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(kMasterCeiling, 1), "True Peak Ceiling",
                                                    juce::NormalisableRange<float>(-3.0f, -0.1f, 0.1f), -1.0f));

    return { p.begin(), p.end() };
}
} // namespace params
} // namespace NMix

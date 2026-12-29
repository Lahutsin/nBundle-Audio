#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NAmp::params
{
// Global & Header
inline constexpr const char* kPower        = "power";
inline constexpr const char* kInput        = "input";
inline constexpr const char* kOutput       = "output";
inline constexpr const char* kOversampling = "oversampling";
inline constexpr const char* kCabOn        = "cabOn";

// Pre-FX: Noise Gate + Compressor + Overdrive Pedal
inline constexpr const char* kGateThresh   = "gateThresh";
inline constexpr const char* kCompOn       = "compOn";
inline constexpr const char* kCompAmt      = "compAmt";
inline constexpr const char* kOdOn         = "odOn";
inline constexpr const char* kOdDrive      = "odDrive";
inline constexpr const char* kOdTone       = "odTone";
inline constexpr const char* kOdLevel      = "odLevel";

// Post-FX Pedalboard: Stereo Chorus & Stereo Tape Delay
inline constexpr const char* kChorusOn     = "chorusOn";
inline constexpr const char* kChorusMix    = "chorusMix";
inline constexpr const char* kDelayOn      = "delayOn";
inline constexpr const char* kDelayMs      = "delayMs";
inline constexpr const char* kDelayFb      = "delayFb";
inline constexpr const char* kDelayMix     = "delayMix";

// Amp Head (5 Tube Topologies)
inline constexpr const char* kAmpModel     = "ampModel";
inline constexpr const char* kGain         = "gain";
inline constexpr const char* kBass         = "bass";
inline constexpr const char* kMid          = "mid";
inline constexpr const char* kTreble       = "treble";
inline constexpr const char* kPresence     = "presence";
inline constexpr const char* kDepth        = "depth";
inline constexpr const char* kMaster       = "master";
inline constexpr const char* kBright       = "bright";

// Dual Cabinet IR Mixer & Room
inline constexpr const char* kCabA         = "cabA";
inline constexpr const char* kCabB         = "cabB";
inline constexpr const char* kCabBlend     = "cabBlend";
inline constexpr const char* kCabAHpf      = "cabAHpf";
inline constexpr const char* kCabALpf      = "cabALpf";
inline constexpr const char* kCabBHpf      = "cabBHpf";
inline constexpr const char* kCabBLpf      = "cabBLpf";
inline constexpr const char* kCabAir       = "cabAir";
inline constexpr const char* kCabBPhase    = "cabBPhase";
inline constexpr const char* kRoomMix      = "roomMix";

inline constexpr int kAmpModelCount = 5;
inline constexpr std::array<const char*, kAmpModelCount> kAmpModelNames {
    "Tweed Clean",
    "Brit Crunch",
    "Modern High-Gain",
    "Boutique Vox",
    "Bass SVT"
};

inline constexpr std::array<const char*, kAmpModelCount> kAmpModelShortNames {
    "TWEED",
    "BRIT",
    "MODERN",
    "VOX",
    "BASS SVT"
};

inline constexpr std::array<const char*, kAmpModelCount> kAmpTopologySubtitles {
    "2x 12AX7 CLASS-A PRE  /  6L6 PUSH-PULL POWER AMP",
    "3x 12AX7 + CATHODE FOLLOWER  /  EL34 PLEXI POWER AMP",
    "4x 12AX7 COLD-CLIPPER CASCADE  /  6L6 HIGH-GAIN POWER",
    "EF86 + TOP-BOOST PRE  /  CLASS-A EL84 CHIME POWER",
    "12AX7 + ULTRA-LO/HI PRE  /  6550 SVT BASS STACK"
};

inline constexpr int kCabCount = 6;
inline constexpr std::array<const char*, kCabCount> kCabNames {
    "4x12 V30 (SM57 + R121)",
    "4x12 Greenback (57)",
    "2x12 Open Twin",
    "1x12 Boutique Alnico",
    "8x10 Bass Fridge",
    "1x15 Vintage Bass"
};

inline constexpr std::array<const char*, kCabCount> kCabShortNames {
    "4x12 V30",
    "4x12 GREEN",
    "2x12 TWIN",
    "1x12 BOUTIQUE",
    "8x10 FRIDGE",
    "1x15 VINTAGE"
};

inline constexpr int kOsCount = 2;
inline constexpr std::array<const char*, kOsCount> kOsNames {
    "2x HQ",
    "4x HQ"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> layout;

    auto addBool = [&](const char* id, const char* name, bool defVal)
    {
        layout.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { id, 1 }, name, defVal));
    };

    auto addChoice = [&](const char* id, const char* name, const juce::StringArray& choices, int defIdx)
    {
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { id, 1 }, name, choices, defIdx));
    };

    auto addFloat = [&](const char* id, const char* name, float minV, float maxV, float step, float skew, float defV)
    {
        juce::NormalisableRange<float> range(minV, maxV, step, skew);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { id, 1 }, name, range, defV));
    };

    // Global
    addBool(kPower, "Power", true);
    addFloat(kInput,  "Input",  -24.0f, 24.0f, 0.1f, 1.0f, 0.0f);
    addFloat(kOutput, "Output", -24.0f, 24.0f, 0.1f, 1.0f, 0.0f);
    {
        juce::StringArray osChoices;
        for (auto* s : kOsNames)
            osChoices.add(s);
        addChoice(kOversampling, "Oversampling", osChoices, 1); // 4x HQ default
    }
    addBool(kCabOn, "Cab On", true);

    // Pre-FX
    addFloat(kGateThresh, "Gate Thresh", -80.0f, -20.0f, 0.5f, 1.0f, -68.0f);
    addBool (kCompOn,     "Compressor",  false);
    addFloat(kCompAmt,    "Comp Sustain", 0.0f, 100.0f, 0.5f, 1.0f, 45.0f);
    addBool (kOdOn, "Overdrive", false);
    addFloat(kOdDrive, "OD Drive", 0.0f, 100.0f, 0.5f, 1.0f, 45.0f);
    addFloat(kOdTone,  "OD Tone",  0.0f, 100.0f, 0.5f, 1.0f, 55.0f);
    addFloat(kOdLevel, "OD Level", 0.0f, 100.0f, 0.5f, 1.0f, 65.0f);

    // Amp Head
    {
        juce::StringArray ampChoices;
        for (auto* s : kAmpModelNames)
            ampChoices.add(s);
        addChoice(kAmpModel, "Amp Model", ampChoices, 0);
    }
    addFloat(kGain,     "Gain",     0.0f, 10.0f, 0.05f, 1.0f, 4.5f);
    addFloat(kBass,     "Bass",     0.0f, 10.0f, 0.05f, 1.0f, 5.0f);
    addFloat(kMid,      "Mid",      0.0f, 10.0f, 0.05f, 1.0f, 5.0f);
    addFloat(kTreble,   "Treble",   0.0f, 10.0f, 0.05f, 1.0f, 5.0f);
    addFloat(kPresence, "Presence", 0.0f, 10.0f, 0.05f, 1.0f, 5.0f);
    addFloat(kDepth,    "Depth",    0.0f, 10.0f, 0.05f, 1.0f, 5.0f);
    addFloat(kMaster,   "Master",   0.0f, 10.0f, 0.05f, 1.0f, 5.5f);
    addBool(kBright, "Bright", false);

    // Dual Cabinet IR Mixer & Room
    {
        juce::StringArray cabChoices;
        for (auto* s : kCabNames)
            cabChoices.add(s);
        addChoice(kCabA, "Cab A", cabChoices, 0);
        addChoice(kCabB, "Cab B", cabChoices, 1);
    }
    addFloat(kCabBlend, "Cab Blend", 0.0f,    100.0f,   0.5f,  1.0f,  25.0f);
    addFloat(kCabAHpf,  "Cab A HPF", 40.0f,   300.0f,   1.0f,  0.45f, 75.0f);
    addFloat(kCabALpf,  "Cab A LPF", 3000.0f, 16000.0f, 10.0f, 0.45f, 9500.0f);
    addFloat(kCabBHpf,  "Cab B HPF", 40.0f,   300.0f,   1.0f,  0.45f, 80.0f);
    addFloat(kCabBLpf,  "Cab B LPF", 3000.0f, 16000.0f, 10.0f, 0.45f, 8800.0f);
    addFloat(kCabAir,   "Mic Air",   0.0f,    100.0f,   0.5f,  1.0f,  30.0f);
    addBool(kCabBPhase, "Cab B Phase", false);
    addFloat(kRoomMix,  "Room Mix",  0.0f,    100.0f,   0.5f,  1.0f,  18.0f);

    // Post-FX Pedalboard (off by default, 0 CPU when off)
    addBool (kChorusOn,  "Chorus On",   false);
    addFloat(kChorusMix, "Chorus Mix",   0.0f, 100.0f, 0.5f, 1.0f,  35.0f);
    addBool (kDelayOn,   "Delay On",    false);
    addFloat(kDelayMs,   "Delay Time",  40.0f, 900.0f, 1.0f, 0.6f, 340.0f);
    addFloat(kDelayFb,   "Delay Fb",     0.0f,  85.0f, 0.5f, 1.0f,  38.0f);
    addFloat(kDelayMix,  "Delay Mix",    0.0f, 100.0f, 0.5f, 1.0f,  28.0f);

    return { layout.begin(), layout.end() };
}
} // namespace NAmp::params

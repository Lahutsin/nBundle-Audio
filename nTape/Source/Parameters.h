#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "NBundleDsp.h"

namespace NTape::params
{
// Master & I/O
inline constexpr const char* kPower       = "power";
inline constexpr const char* kMagnitude   = "magnitude";    // 0 .. 100 % global retro macro
inline constexpr const char* kInputDb     = "inputDb";      // -18 .. +18 dB
inline constexpr const char* kOutputDb    = "outputDb";     // -18 .. +18 dB
inline constexpr const char* kMix         = "mix";          // 0 .. 100 %
inline constexpr const char* kAutoGain    = "autoGain";     // Smooth RMS auto-gain

// 1. Noise & Vinyl
inline constexpr const char* kNoiseOn     = "noiseOn";
inline constexpr const char* kNoiseType   = "noiseType";    // 0..4
inline constexpr const char* kNoiseLevel  = "noiseLevel";   // 0 .. 100 %
inline constexpr const char* kNoiseFollow = "noiseFollow";  // 0 .. 100 %
inline constexpr const char* kNoiseTone   = "noiseTone";    // -100 .. +100 %

// 2. Wobble (Wow & Flutter)
inline constexpr const char* kWobbleOn     = "wobbleOn";
inline constexpr const char* kWowDepth     = "wowDepth";     // 0 .. 100 %
inline constexpr const char* kWowRate      = "wowRate";      // 0.1 .. 4.0 Hz
inline constexpr const char* kFlutterDepth = "flutterDepth"; // 0 .. 100 %
inline constexpr const char* kFlutterRate  = "flutterRate";  // 4.0 .. 24.0 Hz
inline constexpr const char* kWobbleStereo = "wobbleStereo"; // 0 .. 100 %

// 3. Distort (2x OS Magnetic Tape Saturation)
inline constexpr const char* kSatOn       = "satOn";
inline constexpr const char* kSatModel    = "satModel";     // 0..4
inline constexpr const char* kSatDrive    = "satDrive";     // 0 .. 100 %
inline constexpr const char* kSatBias     = "satBias";      // -100 .. +100 %
inline constexpr const char* kSatFocus    = "satFocus";     // 0 .. 100 %

// 4. Digital (Bit & Sample-Rate Crush)
inline constexpr const char* kDigitalOn   = "digitalOn";
inline constexpr const char* kBitDepth    = "bitDepth";     // 4 .. 24 bit
inline constexpr const char* kSrReduce    = "srReduce";     // 1000 .. 48000 Hz
inline constexpr const char* kCrushSmooth = "crushSmooth";  // 0 .. 100 %

// 5. Magnetic (Wear & Dropouts)
inline constexpr const char* kMagOn       = "magOn";
inline constexpr const char* kWear        = "wear";         // 0 .. 100 %
inline constexpr const char* kDropouts    = "dropouts";     // 0 .. 100 %
inline constexpr const char* kStereoWear  = "stereoWear";   // 0 .. 100 %

// 6. Space & Tone
inline constexpr const char* kSpaceOn     = "spaceOn";
inline constexpr const char* kSpaceDecay  = "spaceDecay";   // 0.1 .. 3.0 s
inline constexpr const char* kSpaceMix    = "spaceMix";     // 0 .. 100 %
inline constexpr const char* kToneHpf     = "toneHpf";      // 20 .. 2000 Hz
inline constexpr const char* kToneLpf     = "toneLpf";      // 1000 .. 20000 Hz
inline constexpr const char* kWidth       = "width";        // 0 .. 200 %

inline constexpr int kNoiseTypeCount = 5;
inline constexpr std::array<const char*, kNoiseTypeCount> kNoiseTypeNames {
    "VINYL CRACKLE", "CASSETTE HISS", "TAPE 15IPS", "VHS HUM", "RADIO STATIC"
};

inline constexpr int kSatModelCount = 5;
inline constexpr std::array<const char*, kSatModelCount> kSatModelNames {
    "REEL 15IPS", "CASSETTE", "TUBE PRE", "CRUNCH", "OVERDRIVE"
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

    // Master & I/O
    addBool(kPower,       "Power",       true);
    addFloat(kMagnitude,  "Magnitude",    0.0f,  100.0f, 0.1f, 1.0f, 100.0f);
    addFloat(kInputDb,    "Input",      -18.0f,   18.0f, 0.1f, 1.0f,   0.0f);
    addFloat(kOutputDb,   "Output",     -18.0f,   18.0f, 0.1f, 1.0f,   0.0f);
    addFloat(kMix,        "Mix",          0.0f,  100.0f, 0.1f, 1.0f, 100.0f);
    addBool(kAutoGain,    "Auto Gain",   true);

    // 1. Noise & Vinyl
    addBool(kNoiseOn,     "Noise On",     true);
    addChoice(kNoiseType, "Noise Type",
              juce::StringArray { "VINYL CRACKLE", "CASSETTE HISS", "TAPE 15IPS", "VHS HUM", "RADIO STATIC" }, 0);
    addFloat(kNoiseLevel,  "Noise Level",   0.0f,  100.0f, 0.1f, 1.0f, 30.0f);
    addFloat(kNoiseFollow, "Noise Follow",  0.0f,  100.0f, 0.1f, 1.0f, 65.0f);
    addFloat(kNoiseTone,   "Noise Tone", -100.0f,  100.0f, 0.5f, 1.0f,  0.0f);

    // 2. Wobble
    addBool(kWobbleOn,     "Wobble On",     true);
    addFloat(kWowDepth,    "Wow Depth",     0.0f,  100.0f, 0.1f, 1.0f, 32.0f);
    addFloat(kWowRate,     "Wow Rate",      0.1f,    4.0f, 0.01f, 0.55f, 0.65f);
    addFloat(kFlutterDepth,"Flutter Depth", 0.0f,  100.0f, 0.1f, 1.0f, 20.0f);
    addFloat(kFlutterRate, "Flutter Rate",  4.0f,   24.0f, 0.05f, 0.65f, 9.5f);
    addFloat(kWobbleStereo,"Wobble Stereo", 0.0f,  100.0f, 0.1f, 1.0f, 35.0f);

    // 3. Distort
    addBool(kSatOn,       "Distort On",    true);
    addChoice(kSatModel,  "Tape Model",
              juce::StringArray { "REEL 15IPS", "CASSETTE", "TUBE PRE", "CRUNCH", "OVERDRIVE" }, 0);
    addFloat(kSatDrive,   "Drive",          0.0f,  100.0f, 0.1f, 1.0f, 36.0f);
    addFloat(kSatBias,    "Bias",        -100.0f,  100.0f, 0.5f, 1.0f, 12.0f);
    addFloat(kSatFocus,   "Focus",          0.0f,  100.0f, 0.1f, 1.0f, 45.0f);

    // 4. Digital
    addBool(kDigitalOn,   "Digital On",    false);
    addFloat(kBitDepth,   "Bit Depth",      4.0f,   24.0f, 0.1f, 0.65f, 12.0f);
    addFloat(kSrReduce,   "Sample Rate", 1000.0f, 48000.0f, 10.0f, 0.35f, 22000.0f);
    addFloat(kCrushSmooth,"Crush Smooth",   0.0f,  100.0f, 0.1f, 1.0f, 25.0f);

    // 5. Magnetic
    addBool(kMagOn,       "Magnetic On",   true);
    addFloat(kWear,       "Wear",           0.0f,  100.0f, 0.1f, 1.0f, 24.0f);
    addFloat(kDropouts,   "Dropouts",       0.0f,  100.0f, 0.1f, 1.0f, 18.0f);
    addFloat(kStereoWear, "Stereo Wear",    0.0f,  100.0f, 0.1f, 1.0f, 45.0f);

    // 6. Space & Tone
    addBool(kSpaceOn,     "Space On",      true);
    addFloat(kSpaceDecay, "Space Decay",    0.1f,    3.0f, 0.01f, 0.55f, 0.75f);
    addFloat(kSpaceMix,   "Space Mix",      0.0f,  100.0f, 0.1f, 1.0f, 18.0f);
    addFloat(kToneHpf,    "Tone HPF",      20.0f, 2000.0f, 1.0f, 0.35f, 35.0f);
    addFloat(kToneLpf,    "Tone LPF",    1000.0f, 20000.0f, 10.0f, 0.45f, 14500.0f);
    addFloat(kWidth,      "Width",          0.0f,  200.0f, 0.5f, 1.0f, 100.0f);

    return { layout.begin(), layout.end() };
}
} // namespace NTape::params

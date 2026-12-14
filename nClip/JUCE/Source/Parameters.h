#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NClip::params
{
inline constexpr const char* bypass       = "bypass";
inline constexpr const char* clipMode     = "clip_mode";
inline constexpr const char* oversampling = "oversampling";

inline constexpr const char* inputDrive   = "input_drive";
inline constexpr const char* ceiling      = "ceiling";
inline constexpr const char* knee         = "knee";

inline constexpr const char* lowDrive     = "low_drive";
inline constexpr const char* midDrive     = "mid_drive";
inline constexpr const char* highDrive    = "high_drive";
inline constexpr const char* lowXover     = "low_xover";
inline constexpr const char* highXover    = "high_xover";

inline constexpr const char* mix          = "mix";
inline constexpr const char* outputGain   = "output_gain";
inline constexpr const char* autoGain     = "auto_gain";
inline constexpr const char* delta        = "delta";

inline constexpr const char* strictCeiling = "strict_ceiling";
inline constexpr const char* gainLink      = "gain_link";
inline constexpr const char* stereoMode    = "stereo_mode";
inline constexpr const char* mbCurve       = "mb_curve";
inline constexpr const char* lowSolo       = "low_solo";
inline constexpr const char* midSolo       = "mid_solo";
inline constexpr const char* highSolo      = "high_solo";
inline constexpr const char* lowBypass     = "low_bypass";
inline constexpr const char* midBypass     = "mid_bypass";
inline constexpr const char* highBypass    = "high_bypass";

inline constexpr int kModeCount = 5;
inline constexpr std::array<const char*, kModeCount> kModeNames {
    "HARD", "SOFT", "TUBE", "CUBIC", "MULTIBAND"
};
inline constexpr std::array<const char*, kModeCount> kModeShortNames {
    "HARD", "SOFT", "TUBE", "CUBIC", "MULTI"
};

inline constexpr int kOsCount = 4;
inline constexpr std::array<const char*, kOsCount> kOsNames {
    "1x", "2x", "4x", "8x"
};

inline constexpr int kStereoModeCount = 3;
inline constexpr std::array<const char*, kStereoModeCount> kStereoModeNames {
    "L/R", "M/S", "LINKED"
};
inline constexpr std::array<const char*, kStereoModeCount> kStereoModeShortNames {
    "L/R", "M/S", "LINK"
};

inline constexpr int kMbCurveCount = 4;
inline constexpr std::array<const char*, kMbCurveCount> kMbCurveNames {
    "HARD", "SOFT", "TUBE", "CUBIC"
};

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { bypass, 1 }, "Bypass", false));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { clipMode, 1 }, "Clip Mode",
        juce::StringArray { "HARD", "SOFT", "TUBE", "CUBIC", "MULTIBAND" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { oversampling, 1 }, "Oversampling",
        juce::StringArray { "1x", "2x", "4x", "8x" }, 2)); // default 4x

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { inputDrive, 1 }, "Input Drive",
        juce::NormalisableRange<float>(-12.0f, 24.0f, 0.05f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { ceiling, 1 }, "Ceiling",
        juce::NormalisableRange<float>(-12.0f, 0.0f, 0.05f), -0.3f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { knee, 1 }, "Knee",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 15.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lowDrive, 1 }, "Low Drive",
        juce::NormalisableRange<float>(-6.0f, 12.0f, 0.05f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { midDrive, 1 }, "Mid Drive",
        juce::NormalisableRange<float>(-6.0f, 12.0f, 0.05f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { highDrive, 1 }, "High Drive",
        juce::NormalisableRange<float>(-6.0f, 12.0f, 0.05f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { lowXover, 1 }, "Low Xover",
        juce::NormalisableRange<float>(60.0f, 500.0f, 1.0f, 0.45f), 160.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { highXover, 1 }, "High Xover",
        juce::NormalisableRange<float>(1500.0f, 8000.0f, 10.0f, 0.45f), 3200.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { mix, 1 }, "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.5f), 100.0f));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { outputGain, 1 }, "Output",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.05f), 0.0f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { autoGain, 1 }, "Auto-Gain", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { delta, 1 }, "Delta", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { strictCeiling, 1 }, "Strict Ceiling", true));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { gainLink, 1 }, "Gain Link", false));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { stereoMode, 1 }, "Stereo Mode",
        juce::StringArray { "L/R", "M/S", "LINKED" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { mbCurve, 1 }, "Multiband Curve",
        juce::StringArray { "HARD", "SOFT", "TUBE", "CUBIC" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { lowSolo, 1 }, "Low Solo", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { midSolo, 1 }, "Mid Solo", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { highSolo, 1 }, "High Solo", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { lowBypass, 1 }, "Low Bypass", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { midBypass, 1 }, "Mid Bypass", false));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { highBypass, 1 }, "High Bypass", false));

    return { p.begin(), p.end() };
}
} // namespace NClip::params

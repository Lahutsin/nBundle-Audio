#pragma once

#include <array>
#include <cmath>
#include <juce_audio_processors/juce_audio_processors.h>

namespace NDuck::params
{
// Main
static constexpr auto power = "power";
static constexpr auto mode = "mode";
static constexpr auto rate = "rate";
static constexpr auto depth = "depth";
static constexpr auto offset = "offset";
static constexpr auto smooth = "smooth";
static constexpr auto fade = "fade";
static constexpr auto mix = "mix";
static constexpr auto output = "output";

// Sidechain / trigger
static constexpr auto threshold = "threshold";
static constexpr auto hold = "hold";
static constexpr auto lookahead = "lookahead";
static constexpr auto scGain = "scGain";
static constexpr auto scFilter = "scFilter";
static constexpr auto scFreq = "scFreq";
static constexpr auto scQ = "scQ";
static constexpr auto scListen = "scListen";

// 2-Band Split & Channel Target / Audition
static constexpr auto splitMode = "splitMode";
static constexpr auto splitFreq = "splitFreq";
static constexpr auto highDepth = "highDepth";
static constexpr auto channelMode = "channelMode";
static constexpr auto delta = "delta";

// Phase
static constexpr auto rotateOn = "rotateOn";
static constexpr auto rotateAngle = "rotateAngle";
static constexpr auto bassMono = "bassMono";
static constexpr auto bassMonoFreq = "bassMonoFreq";
static constexpr auto matchFreq = "matchFreq";

inline constexpr std::array<const char*, 27> kAllParamIds {
    power, mode, rate, depth, offset, smooth, fade, mix, output,
    threshold, hold, lookahead, scGain, scFilter, scFreq, scQ, scListen,
    splitMode, splitFreq, highDepth, channelMode, delta,
    rotateOn, rotateAngle, bassMono, bassMonoFreq, matchFreq,
};

enum class TriggerMode { sync = 0, midi = 1, audio = 2 };
enum class ScFilterType { off = 0, lowPass = 1, bandPass = 2, highPass = 3 };
enum class ChannelMode { stereo = 0, mid = 1, side = 2 };

inline constexpr std::array<const char*, 3> kModeNames { "Sync", "MIDI", "Audio" };

struct RateInfo
{
    const char* name;
    double quarterNotes; // cycle length in quarter notes
};

inline constexpr std::array<RateInfo, 17> kRates { {
    { "4/1", 16.0 }, { "2/1", 8.0 }, { "1/1", 4.0 }, { "1/2D", 3.0 }, { "1/2", 2.0 }, { "1/2T", 4.0 / 3.0 },
    { "1/4D", 1.5 }, { "1/4", 1.0 }, { "1/4T", 2.0 / 3.0 }, { "1/8D", 0.75 }, { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 },
    { "1/16D", 0.375 }, { "1/16", 0.25 }, { "1/16T", 1.0 / 6.0 }, { "1/32", 0.125 }, { "1/32T", 1.0 / 12.0 },
} };

inline constexpr int kDefaultRateIndex = 7; // 1/4

inline double rateQuarterNotes(int index)
{
    return kRates[static_cast<size_t>(juce::jlimit(0, static_cast<int>(kRates.size()) - 1, index))].quarterNotes;
}

inline juce::StringArray rateNames()
{
    juce::StringArray names;
    for (const auto& r : kRates)
        names.add(r.name);
    return names;
}

inline juce::NormalisableRange<float> frequencyRange(float minHz, float maxHz)
{
    return { minHz, maxHz,
             [] (float start, float end, float p) { return start * std::pow(end / start, p); },
             [] (float start, float end, float v) { return std::log(v / start) / std::log(end / start); },
             [] (float, float, float v) { return std::round(v); } };
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    const auto label = [] (const juce::String& text) { return AudioParameterFloatAttributes{}.withLabel(text); };
    const auto addFloat = [&p] (const char* id, const char* name, NormalisableRange<float> range, float def, AudioParameterFloatAttributes attr)
    {
        p.emplace_back(std::make_unique<AudioParameterFloat>(ParameterID{ id, 1 }, name, range, def, attr));
    };
    const auto addChoice = [&p] (const char* id, const char* name, StringArray choices, int def)
    {
        p.emplace_back(std::make_unique<AudioParameterChoice>(ParameterID{ id, 1 }, name, choices, def));
    };
    const StringArray offOn { "Off", "On" };

    addChoice(power, "Power", offOn, 1);
    addChoice(mode, "Trigger", { kModeNames[0], kModeNames[1], kModeNames[2] }, 0);
    addChoice(rate, "Rate", rateNames(), kDefaultRateIndex);
    addFloat(depth, "Depth", { 0.0f, 100.0f, 0.1f }, 100.0f, label("%"));
    addFloat(offset, "Offset", { -50.0f, 50.0f, 0.1f }, 0.0f, label("%"));
    addFloat(smooth, "Smooth", { 0.0f, 20.0f, 0.01f, 0.5f }, 1.0f, label("ms"));
    // Raised-cosine fade into each new cycle: in SYNC it ends exactly on the beat (no step at the
    // cycle wrap), in MIDI/AUDIO it starts at the hit.
    addFloat(fade, "Fade", { 0.0f, 50.0f, 0.1f, 0.5f }, 10.0f, label("ms"));
    addFloat(mix, "Mix", { 0.0f, 100.0f, 0.1f }, 100.0f, label("%"));
    addFloat(output, "Track Gain", { -24.0f, 24.0f, 0.01f }, 0.0f, label("dB"));


    addFloat(threshold, "SC Threshold", { -60.0f, 0.0f, 0.1f }, -18.0f, label("dB"));
    addFloat(hold, "SC Hold", { 5.0f, 500.0f, 1.0f, 0.5f }, 60.0f, label("ms"));
    addFloat(lookahead, "SC Lookahead", { 0.0f, 15.0f, 0.1f }, 0.0f, label("ms"));
    addFloat(scGain, "SC Gain", { -24.0f, 24.0f, 0.01f }, 0.0f, label("dB"));
    addChoice(scFilter, "SC Filter", { "Off", "Low Pass", "Band Pass", "High Pass" }, 0);
    addFloat(scFreq, "SC Freq", frequencyRange(20.0f, 20000.0f), 150.0f, label("Hz"));
    addFloat(scQ, "SC Q", { 0.3f, 10.0f, 0.01f, 0.5f }, 0.71f, AudioParameterFloatAttributes{});
    addChoice(scListen, "SC Listen", offOn, 0);

    addChoice(splitMode, "Band Mode", { "Full", "Split" }, 0);
    addFloat(splitFreq, "Split Freq", frequencyRange(40.0f, 2000.0f), 180.0f, label("Hz"));
    addFloat(highDepth, "High Depth", { 0.0f, 100.0f, 0.1f }, 0.0f, label("%"));
    addChoice(channelMode, "Channel Target", { "Stereo", "Mid", "Side" }, 0);
    addChoice(delta, "Delta", offOn, 0);

    addChoice(rotateOn, "Phase Rotate", offOn, 0);
    addFloat(rotateAngle, "Rotate Angle", { 0.0f, 360.0f, 1.0f }, 0.0f, label(juce::CharPointer_UTF8("\xc2\xb0")));
    addChoice(bassMono, "Bass Mono", offOn, 0);
    addFloat(bassMonoFreq, "Bass Mono Freq", frequencyRange(20.0f, 500.0f), 120.0f, label("Hz"));
    // Phase Match analyses kick and bass below this frequency (UI setting, saved with the project).
    addFloat(matchFreq, "Match Below", frequencyRange(40.0f, 400.0f), 120.0f, label("Hz"));

    return { p.begin(), p.end() };
}
} // namespace NDuck::params

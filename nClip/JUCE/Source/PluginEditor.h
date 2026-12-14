#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class ClipperOledDisplay : public juce::Component
{
public:
    explicit ClipperOledDisplay(NClipAudioProcessor& proc);

    void updateData(const NClip::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    NClipAudioProcessor& processor;
    NClip::MeterSnapshot latestMeters {};
    std::array<NClip::HistoryFrame, NClip::Processor::kHistorySize> history {};
};

class NClipAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit NClipAudioProcessorEditor(NClipAudioProcessor&);
    ~NClipAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void updatePresetDisplay();
    void refreshControlStates();
    static juce::File getUserPresetDir();

    NClipAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NClip::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Header Bar
    juce::ToggleButton powerBtn;
    juce::TextButton prevPresetBtn { "<" };
    nbundle::PresetDisplay presetDisplay;
    juce::TextButton nextPresetBtn { ">" };
    juce::TextButton savePresetBtn { "SAVE" };
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    juce::String currentUserPresetPath;
    juce::TextButton slotABtn { "A" };
    juce::TextButton copyABBtn { ">" };
    juce::TextButton slotBBtn { "B" };
    juce::TextButton undoBtn { "UNDO" };
    juce::TextButton redoBtn { "REDO" };
    juce::ToggleButton deltaBtn { "DELTA" };
    juce::ToggleButton autoGainBtn { "AUTO" };
    juce::TextButton stereoModeBtn { "L/R" };
    juce::TextButton osBtn { "4x" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<ClipperOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Lower Deck: Clip Mode & Ceiling
    std::array<juce::TextButton, NClip::params::kModeCount> modeBtns;
    juce::ToggleButton strictCeilingBtn { "STRICT" };
    juce::Slider inputDriveSlider;
    juce::Slider ceilingSlider;
    juce::Slider kneeSlider;

    // Lower Deck: Multiband Clip
    juce::TextButton mbCurveBtn { "HARD" };
    juce::ToggleButton lowSoloBtn { "S" };
    juce::ToggleButton midSoloBtn { "S" };
    juce::ToggleButton highSoloBtn { "S" };
    juce::ToggleButton lowBypassBtn { "B" };
    juce::ToggleButton midBypassBtn { "B" };
    juce::ToggleButton highBypassBtn { "B" };
    juce::Slider lowDriveSlider;
    juce::Slider midDriveSlider;
    juce::Slider highDriveSlider;
    juce::Slider lowXoverSlider;
    juce::Slider highXoverSlider;

    // Lower Deck: Output & Mix
    juce::ToggleButton gainLinkBtn { "LINK" };
    juce::Slider mixSlider;
    juce::Slider outputGainSlider;

    // Attachments
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    // Cached layout rectangles for paint()
    juce::Rectangle<int> modeCardRect;
    juce::Rectangle<int> multibandCardRect;
    juce::Rectangle<int> outputCardRect;
    juce::Rectangle<int> infoWellRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NClipAudioProcessorEditor)
};

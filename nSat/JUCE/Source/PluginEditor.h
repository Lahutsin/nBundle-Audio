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

class SatOledDisplay : public juce::Component
{
public:
    explicit SatOledDisplay(NSatAudioProcessor& proc);

    void updateData(const NSat::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    NSatAudioProcessor& processor;
    NSat::MeterSnapshot snap {};
    std::array<float, 3> smoothBandSat { 0.0f, 0.0f, 0.0f };
    float smoothInPk { 0.0f };
    float smoothOutPk { 0.0f };
};

class NSatAudioProcessorEditor : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit NSatAudioProcessorEditor(NSatAudioProcessor&);
    ~NSatAudioProcessorEditor() override;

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
    void showBandModelMenu(const char* paramId, juce::TextButton& anchor);
    static juce::File getUserPresetDir();

    NSatAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NSat::MeterSnapshot currentMeters {};
    std::array<float, 3> smoothCardSat { 0.0f, 0.0f, 0.0f };
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Top Header Bar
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
    juce::TextButton osBtn { "2x" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<SatOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Lower Deck: Model & Analog
    std::array<juce::TextButton, NSat::params::kModelCount> modelBtns;
    juce::ToggleButton multibandBtn { "3-BAND" };
    juce::Slider biasSlider;
    juce::Slider sagSlider;
    juce::Slider envDriveSlider;
    juce::Slider wowSlider;
    juce::Slider toneSlider;
    juce::Slider msSlider;

    // Lower Deck: Low / Mid / High Bands
    juce::TextButton lowModelBtn { "MODEL: GLOBAL" };
    juce::Slider lowDriveSlider, lowLevelSlider, lowXoverSlider;
    juce::ToggleButton lowSoloBtn { "S" }, lowBypassBtn { "B" };

    juce::TextButton midModelBtn { "MODEL: GLOBAL" };
    juce::Slider midDriveSlider, midLevelSlider;
    juce::ToggleButton midSoloBtn { "S" }, midBypassBtn { "B" };

    juce::TextButton highModelBtn { "MODEL: GLOBAL" };
    juce::Slider highDriveSlider, highLevelSlider, highXoverSlider;
    juce::ToggleButton highSoloBtn { "S" }, highBypassBtn { "B" };

    // Lower Deck: Master & Tone Guard
    juce::Slider preHpfSlider;
    juce::Slider postLpfSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;

    // Attachments
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    // Cached card rects
    juce::Rectangle<int> modelCardRect;
    juce::Rectangle<int> lowCardRect;
    juce::Rectangle<int> midCardRect;
    juce::Rectangle<int> highCardRect;
    juce::Rectangle<int> masterCardRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NSatAudioProcessorEditor)
};

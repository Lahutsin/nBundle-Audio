#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class LimiterOledDisplay : public juce::Component
{
public:
    explicit LimiterOledDisplay(NLimitAudioProcessor& proc);

    void updateData(const NLimit::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    NLimitAudioProcessor& processor;
    NLimit::MeterSnapshot latestMeters {};
    std::array<NLimit::HistoryFrame, NLimit::Processor::kHistorySize> history {};
};

class LimiterMeterBridge : public juce::Component
{
public:
    void setMeters(const NLimit::MeterSnapshot& m, float ceilingDb);
    void paint(juce::Graphics& g) override;

private:
    void drawLedBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb, float ceilingDb, bool showCeiling);
    void drawGrLedBar(juce::Graphics& g, juce::Rectangle<float> r, float grDb, float maxGrDb);

    NLimit::MeterSnapshot snap {};
    float currentCeilingDb { -1.0f };
    float holdInL { -60.0f }, holdInR { -60.0f };
    float holdOutL { -60.0f }, holdOutR { -60.0f };
    float smoothInL { -60.0f }, smoothInR { -60.0f };
    float smoothOutL { -60.0f }, smoothOutR { -60.0f };
    float smoothGr { 0.0f };
};

class NLimitAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit NLimitAudioProcessorEditor(NLimitAudioProcessor&);
    ~NLimitAudioProcessorEditor() override;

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

    NLimitAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NLimit::MeterSnapshot currentMeters {};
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
    juce::ToggleButton unityBtn { "UNITY" };
    juce::ToggleButton deltaBtn { "DELTA" };
    juce::TextButton osBtn { "OS 4x" };
    juce::TextButton scaleBtn { "100%" };
    juce::TextButton resetMetersBtn { "RST" };

    // Main visualizers
    std::unique_ptr<LimiterOledDisplay> oledDisplay;
    juce::TextButton lufsTargetBtn { "TGT: OFF" };
    LimiterMeterBridge meterBridge;

    // Algorithm & Output Card
    std::array<juce::TextButton, NLimit::params::kAlgoCount> algoBtns;
    juce::ToggleButton truePeakBtn { "TRUE PEAK" };
    juce::ToggleButton autoRelBtn { "AUTO REL" };
    std::array<juce::TextButton, NLimit::params::kDitherCount> ditherBtns;
    std::array<juce::TextButton, NLimit::params::kDitherShapeCount> ditherShapeBtns;

    // Limiter Knobs
    juce::Slider inputGainSlider;
    juce::Slider ceilingSlider;
    juce::Slider punchSlider;
    juce::Slider linkSlider;
    juce::Slider transientLinkSlider;
    juce::Slider lookaheadSlider;
    juce::Slider attackSlider;
    juce::Slider releaseSlider;

    // Attachments
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    // Card layout rectangles (cached for paint)
    juce::Rectangle<int> algoCardRect;
    juce::Rectangle<int> controlsCardRect;
    juce::Rectangle<int> infoWellRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NLimitAudioProcessorEditor)
};

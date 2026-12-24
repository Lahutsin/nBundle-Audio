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

class DeEssOledDisplay : public juce::Component,
                         public juce::SettableTooltipClient
{
public:
    explicit DeEssOledDisplay(NDeEssAudioProcessor& proc);
    ~DeEssOledDisplay() override;

    void updateData(const NDeEss::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

private:
    float freqToX(float hz, const juce::Rectangle<float>& plot) const noexcept;
    float xToFreq(float x, const juce::Rectangle<float>& plot) const noexcept;
    float sensDbToY(float db, const juce::Rectangle<float>& plot) const noexcept;
    float yToSensDb(float y, const juce::Rectangle<float>& plot) const noexcept;
    int   hitTestSensNode(juce::Point<float> pos, const juce::Rectangle<float>& plot) const noexcept;
    juce::Rectangle<float> getPlotArea() const noexcept;

    NDeEssAudioProcessor& processor;
    NDeEss::MeterSnapshot latestMeters {};
    NDeEss::SpectrumSnapshot spectrum {};
    float dragStartThresh { -20.0f };
    float dragStartY { 0.0f };
    int   activeDragSensNode { -1 };
    int   hoveredSensNode { -1 };
    juce::RangedAudioParameter* draggedSensParam { nullptr };
    juce::RangedAudioParameter* draggedFreqParam { nullptr };
    juce::RangedAudioParameter* draggedThreshParam { nullptr };
};

class NDeEssAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit NDeEssAudioProcessorEditor(NDeEssAudioProcessor&);
    ~NDeEssAudioProcessorEditor() override;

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

    NDeEssAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    int lastRenderedMode { -1 };
    bool lastRenderedRel { true };
    int lastRenderedLat { -1 };
    float lastRenderedPeakGr { -1.0f };
    NDeEss::MeterSnapshot currentMeters {};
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
    juce::ToggleButton extScBtn    { "EXT SC" };
    juce::ToggleButton scListenBtn { "SC LISTEN" };
    juce::ToggleButton deltaBtn    { "DELTA" };
    juce::ToggleButton autoBtn     { "AUTO" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<DeEssOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Lower Deck - Mode & Channel Mode buttons
    std::array<juce::TextButton, NDeEss::params::kModeCount> modeBtns;
    std::array<juce::TextButton, NDeEss::params::kChCount>   chModeBtns;

    // Lower Deck - Knobs
    juce::Slider freqSlider;
    juce::Slider widthSlider;
    juce::Slider thresholdSlider;
    juce::Slider rangeSlider;
    juce::Slider sharpnessSlider;
    juce::Slider attackSlider;
    juce::Slider releaseSlider;
    juce::Slider lookaheadSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;

    // Attachments
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    // Card layout rectangles
    juce::Rectangle<int> focusCardRect;
    juce::Rectangle<int> detectionCardRect;
    juce::Rectangle<int> dynamicsCardRect;
    juce::Rectangle<int> outputCardRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NDeEssAudioProcessorEditor)
};

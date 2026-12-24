#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class GateOledDisplay : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    explicit GateOledDisplay(NGateAudioProcessor& proc);
    ~GateOledDisplay() override;

    void updateData(const NGate::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    enum class DragTarget { None, Threshold, Hysteresis };

    juce::Rectangle<float> getPlotArea() const noexcept;
    float dbToY(float db, juce::Rectangle<float> plot) const noexcept;
    float yToDb(float y, juce::Rectangle<float> plot) const noexcept;
    DragTarget hitTestTarget(const juce::MouseEvent& e) const noexcept;

    NGateAudioProcessor& processor;
    NGate::MeterSnapshot latestMeters {};
    std::array<NGate::HistoryPoint, NGate::Processor::kHistorySize> history {};
    DragTarget dragTarget { DragTarget::None };
    DragTarget hoverTarget { DragTarget::None };
    juce::RangedAudioParameter* activeDragParam { nullptr };
    float dragStartY { 0.0f };
    float dragStartHystDb { 0.0f };
};

class NGateAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit NGateAudioProcessorEditor(NGateAudioProcessor&);
    ~NGateAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment   = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment   = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void timerCallback() override;
    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void updatePresetDisplay();
    void refreshControlStates();
    static juce::File getUserPresetDir();

    NGateAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NGate::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::array<double, 16> lastUiState {};
    bool uiStateInitialized { false };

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
    juce::ToggleButton scListenBtn { "SC LISTEN" };
    juce::ToggleButton extScBtn { "EXT SC" };
    juce::ToggleButton deltaBtn { "DELTA" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<GateOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Gate Engine
    std::array<juce::TextButton, NGate::params::kModeCount> modeBtns;
    std::array<juce::TextButton, NGate::params::kStereoModeCount> stereoModeBtns;
    std::array<juce::TextButton, NGate::params::kTrigModeCount> trigModeBtns;
    juce::Slider thresholdSlider;
    juce::Slider hysteresisSlider;
    juce::Slider rangeSlider;
    juce::Slider ratioSlider;
    juce::Slider kneeSlider;
    juce::Slider lookaheadSlider;

    // Card 2: Envelope & Sidechain
    juce::ToggleButton splitGateBtn { "SPLIT" };
    juce::TextButton scSlopeBtn { "24 dB" };
    juce::ToggleButton midiTriggerBtn { "MIDI IN" };
    juce::ToggleButton midiOutBtn { "MIDI OUT" };
    juce::ComboBox midiNoteBox;
    juce::Slider attackSlider;
    juce::Slider holdSlider;
    juce::Slider releaseSlider;
    juce::Slider mixSlider;
    juce::Slider scHpfSlider;
    juce::Slider scLpfSlider;
    juce::Slider splitFreqSlider;
    juce::Slider dynCloseSlider;
    juce::Slider outputSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> scListenAtt;
    std::unique_ptr<ButtonAttachment> extScAtt;
    std::unique_ptr<ButtonAttachment> deltaAtt;
    std::unique_ptr<ButtonAttachment> splitGateAtt;
    std::unique_ptr<ButtonAttachment> midiTriggerAtt;
    std::unique_ptr<ButtonAttachment> midiOutAtt;
    std::unique_ptr<ComboBoxAttachment> midiNoteAtt;

    std::unique_ptr<SliderAttachment> thresholdAtt, hysteresisAtt, rangeAtt, ratioAtt, kneeAtt, lookaheadAtt;
    std::unique_ptr<SliderAttachment> attackAtt, holdAtt, releaseAtt, mixAtt;
    std::unique_ptr<SliderAttachment> scHpfAtt, scLpfAtt, splitFreqAtt, dynCloseAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NGateAudioProcessorEditor)
};

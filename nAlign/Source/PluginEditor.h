#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class AlignOledDisplay : public juce::Component
{
public:
    explicit AlignOledDisplay(NAlignAudioProcessor& proc);

    void updateData(const NAlign::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    NAlignAudioProcessor& processor;
    NAlign::MeterSnapshot latestMeters {};
    std::array<float, NAlign::Processor::kCorrCurvePoints> corrCurve {};
    std::array<float, NAlign::Processor::kScopeSize> scopeRef {};
    std::array<float, NAlign::Processor::kScopeSize> scopeTgt {};
    std::array<float, NAlign::Processor::kWaveformSize> waveRef {};
    std::array<float, NAlign::Processor::kWaveformSize> waveTgt {};
};

class NAlignAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer
{
public:
    explicit NAlignAudioProcessorEditor(NAlignAudioProcessor&);
    ~NAlignAudioProcessorEditor() override;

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

    NAlignAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NAlign::MeterSnapshot currentMeters {};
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
    juce::ToggleButton pdcModeBtn { "ZERO LAT" };
    juce::TextButton autoAlignBtn { "AUTO ALIGN" };
    juce::TextButton autoPhaseBtn { "AUTO PHASE" };
    juce::ToggleButton autoTrackBtn { "TRACK" };
    juce::TextButton resetBtn { "RESET" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<AlignOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Time, Polarity & Detector
    std::array<juce::TextButton, NAlign::params::kModeCount> modeBtns;
    juce::TextButton detectModeBtn { "GCC-PHAT" };
    juce::ToggleButton invertBtn { "INVERT 180" };
    juce::Slider delayMsSlider;
    juce::Slider fineSamplesSlider;
    juce::Slider focusHpfSlider;
    juce::Slider focusLpfSlider;

    // Card 2: Phase Rotation, Monitor & Output
    std::array<juce::TextButton, NAlign::params::kMonitorModeCount> monitorBtns;
    juce::Slider phaseDegSlider;
    juce::Slider phaseFreqSlider;
    juce::Slider lowPhaseDegSlider;
    juce::Slider lowXoverHzSlider;
    juce::Slider mixSlider;
    juce::Slider trimDbSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> pdcModeAtt;
    std::unique_ptr<ButtonAttachment> autoTrackAtt;
    std::unique_ptr<ButtonAttachment> invertAtt;
    std::unique_ptr<SliderAttachment> delayMsAtt;
    std::unique_ptr<SliderAttachment> fineSamplesAtt;
    std::unique_ptr<SliderAttachment> focusHpfAtt;
    std::unique_ptr<SliderAttachment> focusLpfAtt;
    std::unique_ptr<SliderAttachment> phaseDegAtt;
    std::unique_ptr<SliderAttachment> phaseFreqAtt;
    std::unique_ptr<SliderAttachment> lowPhaseDegAtt;
    std::unique_ptr<SliderAttachment> lowXoverHzAtt;
    std::unique_ptr<SliderAttachment> mixAtt;
    std::unique_ptr<SliderAttachment> trimDbAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NAlignAudioProcessorEditor)
};

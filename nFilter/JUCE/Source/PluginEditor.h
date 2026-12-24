#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class FilterOledDisplay : public juce::Component
{
public:
    explicit FilterOledDisplay(NFilterAudioProcessor& proc);

    void updateData(const NFilter::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> getFreqPlotBox() const noexcept;
    juce::Rectangle<float> getStepSeqBox() const noexcept;
    float freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> plot) const noexcept;
    float dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept;
    float yToRes(float y, juce::Rectangle<float> plot) const noexcept;
    float resToY(float resPct, juce::Rectangle<float> plot) const noexcept;
    void handleStepDrag(juce::Point<float> pos);
    void setPadCutoffRes(juce::Point<float> pos);

    NFilterAudioProcessor& processor;
    NFilter::MeterSnapshot latestMeters {};
    int dragMode { 0 }; // 0=none, 1=filter plot, 2=step seq
    int activeStepDragIdx { -1 };
    bool hoverPlot { false };
};

class NFilterAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit NFilterAudioProcessorEditor(NFilterAudioProcessor&);
    ~NFilterAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void timerCallback() override;
    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void updatePresetDisplay();
    void refreshControlStates();
    static juce::File getUserPresetDir();

    NFilterAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NFilter::MeterSnapshot currentMeters {};
    double lastShownBpm { -1.0 };
    float lastShownFc { -1.0f };
    bool lastShownTrig { false };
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
    juce::ToggleButton mixLockBtn { "MIX LOCK" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<FilterOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Filter Core
    std::array<juce::TextButton, NFilter::params::kFilterModeCount> filterModeBtns;
    std::array<juce::TextButton, NFilter::params::kFilterRoutingCount> filterRoutingBtns;
    std::array<juce::TextButton, NFilter::params::kDrivePosCount> drivePosBtns;
    juce::ComboBox filterBModeBox;
    juce::Slider filterBMorphSlider;
    juce::Slider cutoffSlider;
    juce::Slider resonanceSlider;
    juce::Slider driveSlider;
    juce::Slider spreadSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;
    juce::Slider midiTrackSlider;
    juce::Slider midiVelSlider;

    // Card 2: Modulation Matrix
    std::array<juce::TextButton, NFilter::params::kLfoShapeCount> lfoShapeBtns;
    juce::ToggleButton lfoSyncBtn { "LFO SYNC" };
    juce::ComboBox lfoSyncDivBox;
    juce::Slider lfoRateSlider;
    juce::Slider lfoDepthSlider;
    juce::Slider lfoStereoSlider;

    juce::Slider envDepthSlider;
    juce::Slider envAttackSlider;
    juce::Slider envReleaseSlider;

    juce::ToggleButton stepSyncBtn { "STEP SYNC" };
    juce::ComboBox stepSyncDivBox;
    juce::ComboBox stepLengthBox;
    juce::Slider stepRateSlider;
    juce::Slider stepDepthSlider;
    juce::Slider stepSmoothSlider;

    juce::ToggleButton trigResetBtn { "TRIG RST" };
    juce::Slider trigThreshSlider;
    juce::ToggleButton extScBtn { "EXT SC" };
    juce::ToggleButton midiRetrigBtn { "MIDI" };
    juce::ToggleButton midiEnvBtn { "MIDI ENV" };

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> mixLockAtt;

    std::unique_ptr<ComboAttachment>  filterBModeAtt;
    std::unique_ptr<SliderAttachment> filterBMorphAtt;
    std::unique_ptr<SliderAttachment> cutoffAtt;
    std::unique_ptr<SliderAttachment> resonanceAtt;
    std::unique_ptr<SliderAttachment> driveAtt;
    std::unique_ptr<SliderAttachment> spreadAtt;
    std::unique_ptr<SliderAttachment> mixAtt;
    std::unique_ptr<SliderAttachment> outputAtt;
    std::unique_ptr<SliderAttachment> midiTrackAtt;
    std::unique_ptr<SliderAttachment> midiVelAtt;

    std::unique_ptr<ButtonAttachment> lfoSyncAtt;
    std::unique_ptr<ComboAttachment>  lfoSyncDivAtt;
    std::unique_ptr<SliderAttachment> lfoRateAtt;
    std::unique_ptr<SliderAttachment> lfoDepthAtt;
    std::unique_ptr<SliderAttachment> lfoStereoAtt;

    std::unique_ptr<SliderAttachment> envDepthAtt;
    std::unique_ptr<SliderAttachment> envAttackAtt;
    std::unique_ptr<SliderAttachment> envReleaseAtt;

    std::unique_ptr<ButtonAttachment> stepSyncAtt;
    std::unique_ptr<ComboAttachment>  stepSyncDivAtt;
    std::unique_ptr<SliderAttachment> stepRateAtt;
    std::unique_ptr<SliderAttachment> stepDepthAtt;
    std::unique_ptr<SliderAttachment> stepSmoothAtt;

    std::unique_ptr<ButtonAttachment> trigResetAtt;
    std::unique_ptr<SliderAttachment> trigThreshAtt;
    std::unique_ptr<ButtonAttachment> extScAtt;
    std::unique_ptr<ButtonAttachment> midiRetrigAtt;
    std::unique_ptr<ButtonAttachment> midiEnvAtt;

    static constexpr int kBaseW = 1140;
    static constexpr int kBaseH = 600;
    static constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
    static constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NFilterAudioProcessorEditor)
};

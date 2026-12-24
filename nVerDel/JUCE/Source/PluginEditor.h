#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class VerDelOledDisplay : public juce::Component
{
public:
    explicit VerDelOledDisplay(NVerDelAudioProcessor& proc);

    void updateData(const NVerDel::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    std::function<void()> onRoutingClicked;
    std::function<void(int)> onColorClicked;

private:
    juce::Rectangle<float> getEqBox() const noexcept;
    float freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> plot) const noexcept;
    float dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept;

    int activeEqHandle { 0 }; // 0=none, 1=HPF, 2=LPF
    int hoverEqHandle  { 0 };
    juce::RangedAudioParameter* activeEqParam { nullptr };

    mutable NVerDel::Processor::ColorEqModel cachedColorEq;
    mutable int cachedColorMode { -1 };
    mutable float cachedRevHpf { -1.0f };
    mutable float cachedRevLpf { -1.0f };
    mutable double cachedSr { -1.0 };
    void ensureColorEqCurrent() const noexcept;

    NVerDelAudioProcessor& processor;
    NVerDel::MeterSnapshot latestMeters {};
    std::array<float, NVerDel::Processor::kHistorySize> revHistory {};
    std::array<float, NVerDel::Processor::kHistorySize> echoHistory {};

    juce::TextButton routingBtn { "ECHO > REV" };
    std::array<juce::TextButton, NVerDel::params::kColorModeCount> colorBtns;
};

class NVerDelAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer
{
public:
    explicit NVerDelAudioProcessorEditor(NVerDelAudioProcessor&);
    ~NVerDelAudioProcessorEditor() override;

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
    void handleTapTempo();
    static juce::File getUserPresetDir();
    static juce::String fmtSec(double sec);

    NVerDelAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NVerDel::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;
    uint64_t lastReadoutHash { 0 };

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
    juce::ToggleButton freezeBtn { "FREEZE" };
    juce::ToggleButton mixLockBtn { "MIX LOCK" };
    juce::ToggleButton killDryBtn { "KILL DRY" };
    juce::TextButton clearBtn { "CLEAR" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<VerDelOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Reverb Engine
    std::array<juce::TextButton, NVerDel::params::kRevModeCount> revModeBtns;
    juce::Slider revDecaySlider;
    juce::Slider revPreDelaySlider;
    juce::Slider revSizeSlider;
    juce::Slider revModRateSlider;
    juce::Slider revModDepthSlider;
    juce::Slider revDiffusionSlider;
    juce::Slider revHpfSlider;
    juce::Slider revLpfSlider;
    juce::Slider revShimmerSlider;
    juce::Slider revLevelSlider;
    juce::ToggleButton revPreSyncBtn { "PRE SYNC" };
    juce::ComboBox revPreSyncDivBox;
    juce::ComboBox revShimmerPitchBox;

    // Card 2: Echo Engine
    std::array<juce::TextButton, NVerDel::params::kEchoModeCount> echoModeBtns;
    juce::Slider echoDelaySlider;
    juce::Slider echoFeedbackSlider;
    juce::Slider echoSpreadSlider;
    juce::Slider echoOffsetSlider;
    juce::Slider echoDriveDetuneSlider;
    juce::Slider echoHpfSlider;
    juce::Slider echoLpfSlider;
    juce::Slider echoLevelSlider;
    juce::TextButton echoTapBtn { "TAP" };
    juce::TextButton echoTimeModeBtn { "GLIDE" };
    juce::ToggleButton echoSyncBtn { "SYNC" };
    juce::ComboBox echoSyncDivBox;
    juce::ComboBox echoSyncDivRBox;
    juce::ComboBox echoPitchBox;
    juce::ComboBox echoPatternBox;
    juce::ToggleButton echoPingPongBtn { "PING-PONG" };
    juce::ToggleButton echoFreezeBtn { "E-FREEZE" };

    // Tap tempo state
    std::array<double, 4> tapIntervalsMs {};
    int tapCount { 0 };
    double lastTapTimeMs { 0.0 };

    // Card 3: Color & Master
    std::array<juce::TextButton, NVerDel::params::kColorModeCount> colorModeBtns;
    std::array<juce::TextButton, 3> duckTargetBtns;
    juce::Slider widthSlider;
    juce::Slider duckSlider;
    juce::Slider duckReleaseSlider;
    juce::Slider duckHpfSlider;
    juce::Slider duckLpfSlider;
    juce::Slider crossSendSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;
    juce::ToggleButton extScBtn { "EXT SC" };

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> freezeAtt;
    std::unique_ptr<ButtonAttachment> mixLockAtt;
    std::unique_ptr<ButtonAttachment> killDryAtt;
    std::unique_ptr<ButtonAttachment> revPreSyncAtt;
    std::unique_ptr<ComboAttachment>  revPreSyncDivAtt;
    std::unique_ptr<ComboAttachment>  revShimmerPitchAtt;
    std::unique_ptr<ButtonAttachment> echoSyncAtt;
    std::unique_ptr<ComboAttachment>  echoSyncDivAtt;
    std::unique_ptr<ComboAttachment>  echoSyncDivRAtt;
    std::unique_ptr<ComboAttachment>  echoPitchAtt;
    std::unique_ptr<ComboAttachment>  echoPatternAtt;
    std::unique_ptr<ButtonAttachment> echoPingPongAtt;
    std::unique_ptr<ButtonAttachment> echoFreezeAtt;
    std::unique_ptr<ButtonAttachment> extScAtt;

    std::unique_ptr<SliderAttachment> revDecayAtt, revPreDelayAtt, revSizeAtt, revModRateAtt;
    std::unique_ptr<SliderAttachment> revModDepthAtt, revDiffusionAtt, revHpfAtt, revLpfAtt, revShimmerAtt, revLevelAtt;
    std::unique_ptr<SliderAttachment> echoDelayAtt, echoFeedbackAtt, echoSpreadAtt, echoOffsetAtt, echoDriveDetuneAtt, echoHpfAtt, echoLpfAtt, echoLevelAtt;
    std::unique_ptr<SliderAttachment> widthAtt, duckAtt, duckReleaseAtt, duckHpfAtt, duckLpfAtt, crossSendAtt, mixAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NVerDelAudioProcessorEditor)
};

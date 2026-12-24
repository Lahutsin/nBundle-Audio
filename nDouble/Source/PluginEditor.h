#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class DoubleOledDisplay : public juce::Component
{
public:
    explicit DoubleOledDisplay(NDoubleAudioProcessor& proc);

    void updateData(const NDouble::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

    std::function<void(int)> onVoiceModeClicked;

private:
    juce::Rectangle<float> getCloudZone() const noexcept;
    juce::Point<float> getVoiceNodePos(int voiceIndex, const juce::Rectangle<float>& cloudZone) const noexcept;
    int hitTestVoiceNode(juce::Point<float> pos) const noexcept;
    void resetVoice(int voiceIndex);

    NDoubleAudioProcessor& processor;
    NDouble::MeterSnapshot latestMeters {};
    std::array<std::pair<float, float>, NDouble::Processor::kScopePoints> scopeHistory {};
    int hoveredVoice { -1 };
    int draggedVoice { -1 };

    std::array<juce::TextButton, NDouble::params::kVoiceModeCount> voiceModeBtns;
};

class NDoubleAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit NDoubleAudioProcessorEditor(NDoubleAudioProcessor&);
    ~NDoubleAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void timerCallback() override;
    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void updatePresetDisplay();
    void refreshControlStates();
    static juce::File getUserPresetDir();
    static juce::String fmtCents(double cents, bool showPlus = false);

    NDoubleAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NDouble::MeterSnapshot currentMeters {};
    NDouble::MeterSnapshot lastPaintedMeters {};
    int lastPaintedVoiceMode { -1 }, lastPaintedHarmonyMode { -1 };
    bool lastPaintedKillDry { false }, lastPaintedPower { true }, lastPaintedPreSync { false };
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
    juce::ToggleButton killDryBtn { "KILL DRY" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<DoubleOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Voice Engine
    std::array<juce::TextButton, NDouble::params::kVoiceModeCount> voiceModeBtns;
    juce::ComboBox harmonyBox;
    juce::ComboBox harmKeyBox;
    juce::ComboBox harmScaleBox;
    juce::Slider detuneSlider;
    juce::Slider delaySpreadSlider;
    juce::Slider preDelaySlider;
    juce::ToggleButton preSyncBtn { "SYNC" };
    juce::ComboBox preSyncDivBox;
    juce::Slider modulationSlider;
    juce::Slider formantSpreadSlider;
    juce::ToggleButton formantLockBtn { "VOCAL LOCK" };

    // Card 2: Tone & Master
    juce::Slider hpfSlider;
    juce::Slider lpfSlider;
    juce::Slider lowMonoSlider;
    juce::Slider widthSlider;
    juce::Slider duckSlider;
    juce::Slider sibGuardSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> killDryAtt;
    std::unique_ptr<ButtonAttachment> preSyncAtt;
    std::unique_ptr<ButtonAttachment> formantLockAtt;
    std::unique_ptr<ComboBoxAttachment> harmonyAtt, harmKeyAtt, harmScaleAtt, preSyncDivAtt;
    std::unique_ptr<SliderAttachment> detuneAtt, delaySpreadAtt, preDelayAtt, modulationAtt, formantSpreadAtt;
    std::unique_ptr<SliderAttachment> hpfAtt, lpfAtt, lowMonoAtt, widthAtt, duckAtt, sibGuardAtt, mixAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NDoubleAudioProcessorEditor)
};

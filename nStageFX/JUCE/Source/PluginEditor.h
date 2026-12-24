#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class StageOledDisplay : public juce::Component
{
public:
    explicit StageOledDisplay(NStageFXAudioProcessor& proc);

    void updateData(const NStageFX::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    NStageFXAudioProcessor& processor;
    NStageFX::MeterSnapshot latestMeters {};
    std::array<float, NStageFX::Processor::kWaveHistorySize> dryWave {};
    std::array<float, NStageFX::Processor::kWaveHistorySize> wetWave {};
    std::array<uint8_t, NStageFX::Processor::kOverdubSteps> overdubMask {};
};

class PadTouchStrip : public juce::Component
{
public:
    explicit PadTouchStrip(NStageFXAudioProcessor& proc);

    void updateState(bool active, float posPct, int activeDiv, bool overdubOn, int slotIdx);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    void setPosFromMouse(float x);

    NStageFXAudioProcessor& processor;
    bool isActive { false };
    float posPct { 55.0f };
    int activeDiv { 2 };
    bool overdubActive { false };
    int currentSlot { 1 };
    bool dragging { false };
};

class ExitLeverComponent : public juce::Component
{
public:
    explicit ExitLeverComponent(NStageFXAudioProcessor& proc);

    void updateState(bool active, float progress, int modeIdx);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    NStageFXAudioProcessor& processor;
    bool isActive { false };
    float progress { 0.0f };
    int mode { 0 };
    bool mouseHeld { false };
};

// Snapshot button that recalls on left-click and stores on right-click
class SnapshotButton : public juce::TextButton
{
public:
    std::function<void()> onRightClick;
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isRightButtonDown())
        {
            if (onRightClick)
                onRightClick();
            return;
        }
        juce::TextButton::mouseDown(e);
    }
};

class NStageFXAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     public juce::FileDragAndDropTarget,
                                     private juce::Timer
{
public:
    explicit NStageFXAudioProcessorEditor(NStageFXAudioProcessor&);
    ~NStageFXAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

    // Drag & Drop WAV/AIFF/FLAC onto Pad slots
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void loadCustomSampleDialog();
    void updatePresetDisplay();
    void refreshControlStates();
    void handleTapTempo();
    static juce::File getUserPresetDir();

    NStageFXAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 };
    NStageFX::MeterSnapshot currentMeters {};
    int lastMacroMode { -1 };
    int lastPadSlot { -1 };
    bool lastHasCustomSample { false };
    std::unique_ptr<juce::FileChooser> fileChooser;
    bool dragHoveringPad { false };

    // Header Bar
    juce::ToggleButton powerBtn;
    juce::TextButton prevPresetBtn { "<" };
    nbundle::PresetDisplay presetDisplay;
    juce::TextButton nextPresetBtn { ">" };
    juce::TextButton savePresetBtn { "SAVE" };
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    juce::String currentUserPresetPath;

    std::array<SnapshotButton, NStageFXAudioProcessor::kNumSnapshots> snapshotBtns;
    juce::TextButton slotABtn { "A" };
    juce::TextButton copyABBtn { ">" };
    juce::TextButton slotBBtn { "B" };
    juce::TextButton undoBtn { "UNDO" };
    juce::TextButton redoBtn { "REDO" };
    juce::ToggleButton quantizeBtn { "QUANT" };
    juce::ToggleButton bpmSyncBtn { "SYNC" };
    juce::TextButton tapBtn { "TAP" };
    juce::TextButton panicBtn { "CLEAR" };
    juce::TextButton scaleBtn { "100%" };

    // Tap tempo state
    std::array<double, 4> tapIntervalsMs {};
    int tapCount { 0 };
    double lastTapTimeMs { 0.0 };

    // Upper Deck
    std::unique_ptr<StageOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;
    std::array<juce::TextButton, NStageFX::params::kDuckModeCount> duckModeBtns;
    juce::ToggleButton monoSubBtn { "MONO SUB" };
    juce::Slider inputGainSlider;
    juce::Slider fxDuckSlider;
    juce::Slider buildWidthSlider;
    juce::Slider mixSlider;
    juce::Slider outputGainSlider;
    juce::Slider manualBpmSlider;

    // Card 1: Band FX
    juce::ToggleButton bandOnBtn { "ON" };
    std::array<juce::TextButton, NStageFX::params::kBandModeCount> bandModeBtns;
    juce::Slider bandLowSlider;
    juce::Slider bandMidSlider;
    juce::Slider bandHighSlider;
    juce::Slider bandSubSlider;

    // Card 2: Macro FX + Auto-Build Ramp
    juce::ToggleButton macroOnBtn { "ON" };
    juce::ToggleButton macroFreezeBtn { "FREEZE" };
    std::array<juce::TextButton, NStageFX::params::kMacroModeCount> macroModeBtns;
    juce::Slider macroAmountSlider;
    juce::Slider macroSub1Slider;
    juce::Slider macroSub2Slider;

    juce::ToggleButton rampTriggerBtn { "AUTO RAMP" };
    std::array<juce::TextButton, NStageFX::params::kRampBarsCount> rampBarsBtns;
    std::array<juce::TextButton, NStageFX::params::kRampCurveCount> rampCurveBtns;
    juce::ToggleButton rampAutoDropBtn { "DROP" };
    juce::ToggleButton rampPadRollBtn { "ROLL" };

    // Card 3: Exit FX
    juce::ToggleButton exitAutoResetBtn { "AUTO RST" };
    std::array<juce::TextButton, NStageFX::params::kExitModeCount> exitModeBtns;
    std::unique_ptr<ExitLeverComponent> exitLever;
    juce::Slider exitTimeSlider;

    // Card 4: Pad Roll + Shaper + Routing
    std::array<juce::TextButton, NStageFX::params::kPadSlotCount> padSlotBtns;
    juce::TextButton loadSampleBtn { "LOAD" };
    juce::TextButton resetSampleBtn { "RST" };
    juce::TextButton padRoutingBtn { "PRE FX" };
    std::unique_ptr<PadTouchStrip> padTouchStrip;
    juce::Slider padPitchSlider;
    juce::Slider padDecaySlider;
    juce::Slider padToneSlider;
    juce::Slider padLevelSlider;
    juce::ToggleButton padHoldBtn { "HOLD" };
    juce::ToggleButton padOverdubBtn { "OVERDUB" };
    juce::ToggleButton padReverseBtn { "REV" };
    juce::TextButton padClearDubBtn { "CLR DUB" };

    // Cached card rects
    juce::Rectangle<int> upperGlobalCard;
    juce::Rectangle<int> bandCard;
    juce::Rectangle<int> macroCard;
    juce::Rectangle<int> exitCard;
    juce::Rectangle<int> padCard;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt, quantizeAtt, bpmSyncAtt, monoSubAtt;
    std::unique_ptr<ButtonAttachment> bandOnAtt, macroOnAtt, macroFreezeAtt, exitAutoResetAtt;
    std::unique_ptr<ButtonAttachment> rampTriggerAtt, rampAutoDropAtt, rampPadRollAtt;
    std::unique_ptr<ButtonAttachment> padHoldAtt, padOverdubAtt, padReverseAtt;

    std::unique_ptr<SliderAttachment> inputGainAtt, fxDuckAtt, buildWidthAtt, mixAtt, outputGainAtt, manualBpmAtt;
    std::unique_ptr<SliderAttachment> bandLowAtt, bandMidAtt, bandHighAtt, bandSubAtt;
    std::unique_ptr<SliderAttachment> macroAmountAtt, macroSub1Att, macroSub2Att;
    std::unique_ptr<SliderAttachment> exitTimeAtt;
    std::unique_ptr<SliderAttachment> padPitchAtt, padDecayAtt, padToneAtt, padLevelAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NStageFXAudioProcessorEditor)
};

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class NConvOledDisplay : public juce::Component,
                         public juce::FileDragAndDropTarget
{
public:
    explicit NConvOledDisplay(NConvAudioProcessor& proc);

    void updateData(const NConv::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override;

    // FileDragAndDropTarget
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    std::function<void()> onIrDropped;

private:
    juce::Rectangle<float> getWaveBox() const noexcept;
    juce::Rectangle<float> getIrPlotBox(float effectivePreDelayMs) const noexcept;
    juce::Rectangle<float> getEqBox() const noexcept;
    float freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> plot) const noexcept;
    float dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept;
    static bool isSupportedAudioFile(const juce::String& path);

    int activeHandle { 0 }; // 0=none, 1=HPF, 2=LPF, 3=IR Start, 4=IR End Trim
    int hoverHandle  { 0 };
    bool isFileDragOver { false };

    NConvAudioProcessor& processor;
    NConv::MeterSnapshot latestMeters {};
    std::array<float, NConv::Processor::kWaveformPoints> irWaveform {};
};

class NConvAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit NConvAudioProcessorEditor(NConvAudioProcessor&);
    ~NConvAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void timerCallback() override;
    void applyUiScale(int newScaleIndex);
    void savePresetDialog();
    void loadCustomIrDialog(bool slotB);
    void updatePresetDisplay();
    void refreshControlStates();
    static juce::File getUserPresetDir();

    NConvAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NConv::MeterSnapshot currentMeters {};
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
    juce::ToggleButton mixLockBtn { "LOCK" };
    juce::ToggleButton killDryBtn { "KILL DRY" };
    juce::TextButton loadIrBtn { "LOAD A" };
    juce::TextButton loadIrBBtn { "LOAD B" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<NConvOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: IR Engine
    std::array<juce::TextButton, NConv::params::kIrBankCount> irBankBtns;
    juce::ComboBox irBankBBox;
    juce::ToggleButton preDelaySyncBtn { "SYNC" };
    juce::ComboBox preDelayDivBox;
    juce::ToggleButton reverseBtn { "REV" };
    juce::Slider preDelaySlider;
    juce::Slider irStartSlider;
    juce::Slider irTrimSlider;
    juce::Slider irAttackSlider;
    juce::Slider irStretchSlider;
    juce::Slider decaySlider;
    juce::Slider irBlendSlider;

    // Card 2: Tone & Master
    juce::ToggleButton extScBtn { "EXT SC" };
    juce::Slider hpfSlider;
    juce::Slider lpfSlider;
    juce::Slider widthSlider;
    juce::Slider tailModSlider;
    juce::Slider duckSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> mixLockAtt;
    std::unique_ptr<ButtonAttachment> killDryAtt;
    std::unique_ptr<ButtonAttachment> preDelaySyncAtt;
    std::unique_ptr<ComboBoxAttachment> preDelayDivAtt;
    std::unique_ptr<ButtonAttachment> reverseAtt;
    std::unique_ptr<ButtonAttachment> extScAtt;
    std::unique_ptr<SliderAttachment> preDelayAtt, irStartAtt, irTrimAtt, irAttackAtt, irStretchAtt, decayAtt, irBlendAtt;
    std::unique_ptr<SliderAttachment> hpfAtt, lpfAtt, widthAtt, tailModAtt, duckAtt, mixAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NConvAudioProcessorEditor)
};

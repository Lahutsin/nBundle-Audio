#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class NConvOledDisplay : public juce::Component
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

private:
    juce::Rectangle<float> getEqBox() const noexcept;
    float freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> plot) const noexcept;
    float dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept;

    int activeEqHandle { 0 }; // 0=none, 1=HPF, 2=LPF
    int hoverEqHandle  { 0 };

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
    void loadCustomIrDialog();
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
    juce::ToggleButton killDryBtn { "KILL DRY" };
    juce::TextButton loadIrBtn { "LOAD IR" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<NConvOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: IR Engine
    std::array<juce::TextButton, NConv::params::kIrBankCount> irBankBtns;
    juce::ComboBox irBankBBox;
    juce::ToggleButton reverseBtn { "REVERSE IR" };
    juce::Slider preDelaySlider;
    juce::Slider irTrimSlider;
    juce::Slider irStretchSlider;
    juce::Slider decaySlider;
    juce::Slider irBlendSlider;

    // Card 2: Tone & Master
    juce::Slider hpfSlider;
    juce::Slider lpfSlider;
    juce::Slider widthSlider;
    juce::Slider tailModSlider;
    juce::Slider duckSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> killDryAtt;
    std::unique_ptr<ButtonAttachment> reverseAtt;
    std::unique_ptr<ComboBoxAttachment> irBankBAtt;
    std::unique_ptr<SliderAttachment> preDelayAtt, irTrimAtt, irStretchAtt, decayAtt, irBlendAtt;
    std::unique_ptr<SliderAttachment> hpfAtt, lpfAtt, widthAtt, tailModAtt, duckAtt, mixAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NConvAudioProcessorEditor)
};

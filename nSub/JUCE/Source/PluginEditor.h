#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class SubOledDisplay : public juce::Component
{
public:
    explicit SubOledDisplay(NSubAudioProcessor& proc);

    void updateData(const NSub::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    static constexpr int kSpecBins = 160;
    static constexpr float kMinFreq = 20.0f;
    static constexpr float kMaxFreq = 400.0f;

    float freqToX(float hz, float left, float width) const noexcept;
    float dbToY(float db, float top, float height) const noexcept;
    void computeSpectra();

    NSubAudioProcessor& processor;
    NSub::MeterSnapshot snap {};
    float smoothSubAct { 0.0f };
    float smoothHarmAct { 0.0f };
    float smoothSubDb { -60.0f };
    float smoothHarmDb { -60.0f };
    float smoothPhaseCorr { 0.0f };

    juce::dsp::FFT fft { NSub::Processor::kFftOrder };
    juce::dsp::WindowingFunction<float> window { NSub::Processor::kFftSize, juce::dsp::WindowingFunction<float>::hann };

    std::array<float, NSub::Processor::kFftSize> preTime {};
    std::array<float, NSub::Processor::kFftSize> postTime {};
    std::array<float, NSub::Processor::kFftSize * 2> fftBuf {};
    std::array<float, kSpecBins> preDb {};
    std::array<float, kSpecBins> postDb {};
};

class NSubAudioProcessorEditor : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit NSubAudioProcessorEditor(NSubAudioProcessor&);
    ~NSubAudioProcessorEditor() override;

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

    NSubAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    int lastRenderedSubMode { -1 };
    NSub::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Top Header Bar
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
    juce::ToggleButton soloBtn { "SOLO" };
    juce::ToggleButton deltaBtn { "DELTA" };
    juce::ToggleButton autoGainBtn { "AUTO" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<SubOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Lower Deck: SUB GENERATOR
    juce::TextButton subModeDividerBtn { "DIVIDER" };
    juce::TextButton subModePllBtn { "PLL SYNTH" };
    juce::TextButton subModeResoBtn { "RESONATOR" };
    juce::Slider xoverSlider;
    juce::Slider subLevelSlider;
    juce::Slider subLpSlider;
    juce::Slider subPhaseSlider;
    juce::TextButton autoPhaseBtn { "AUTO PHASE" };

    // Lower Deck: PSYCHOACOUSTIC HARMONICS
    juce::Slider harmonicsSlider;
    juce::Slider oddEvenSlider;
    juce::Slider harmCutoffSlider;
    juce::Slider harmShapeSlider;

    // Lower Deck: LOW-END CONTROL
    juce::Slider punchSlider;
    juce::Slider subTightSlider;
    juce::Slider origBassSlider;
    juce::Slider hpfFreqSlider;
    juce::ToggleButton subMonoBtn { "SUB MONO" };
    juce::ToggleButton hpfOnBtn { "HPF 24dB" };

    // Lower Deck: OUTPUT & MIX
    juce::Slider mixSlider;
    juce::Slider outputSlider;
    juce::Slider subLimitSlider;

    // Attachments
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    // Cached card rects
    juce::Rectangle<int> subCardRect;
    juce::Rectangle<int> harmCardRect;
    juce::Rectangle<int> controlCardRect;
    juce::Rectangle<int> outputCardRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NSubAudioProcessorEditor)
};

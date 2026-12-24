#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class ModOledDisplay : public juce::Component
{
public:
    explicit ModOledDisplay(NModAudioProcessor& proc);

    void updateData(const NMod::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    NModAudioProcessor& processor;
    NMod::MeterSnapshot snap {};
    float animPhase { 0.0f };
};

class NModAudioProcessorEditor : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit NModAudioProcessorEditor(NModAudioProcessor&);
    ~NModAudioProcessorEditor() override;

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

    NModAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NMod::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Header bar
    juce::ToggleButton powerBtn;
    juce::TextButton prevPresetBtn { "<" };
    nbundle::PresetDisplay presetDisplay;
    juce::TextButton nextPresetBtn { ">" };
    juce::TextButton savePresetBtn { "SAVE" };
    juce::TextButton slotABtn { "A" };
    juce::TextButton copyABBtn { ">" };
    juce::TextButton slotBBtn { "B" };
    juce::TextButton undoBtn { "UNDO" };
    juce::TextButton redoBtn { "REDO" };
    juce::ToggleButton syncBtn { "SYNC" };
    juce::TextButton scaleBtn { "100%" };

    // Upper display & shared MeterBridge
    std::unique_ptr<ModOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: MODE & LFO
    std::array<juce::TextButton, NMod::params::kModeCount> modeBtns;
    std::array<juce::TextButton, NMod::params::kVoicesCount> voicesBtns;
    std::array<juce::TextButton, NMod::params::kLfoShapeCount> lfoShapeBtns;
    juce::ToggleButton tzfBtn { "TZF" };
    juce::ToggleButton harmTremBtn { "HARM" };
    juce::TextButton barberpoleBtn { "BP: OFF" };
    juce::Slider rateSlider;
    juce::Slider syncDivSlider;
    juce::Slider spreadSlider;

    // Card 2: MODULATION
    juce::ToggleButton extScBtn { "EXT SC" };
    juce::ToggleButton envDuckBtn { "DUCK" };
    juce::Slider depthSlider;
    juce::Slider feedbackSlider;
    juce::Slider envSlider;

    // Card 3: ANALOG TONE
    juce::Slider centerFreqSlider;
    juce::Slider warmthSlider;
    juce::Slider hpfSlider;

    // Card 4: OUTPUT & MIX
    juce::Slider widthSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;

    // Overlay Preset Browser (added last)
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    juce::String currentUserPresetPath;

    // APVTS attachments
    std::unique_ptr<ButtonAttachment> powerAtt, syncAtt, tzfAtt, harmTremAtt, extScAtt, envDuckAtt;
    std::unique_ptr<SliderAttachment> rateAtt, syncDivAtt, spreadAtt;
    std::unique_ptr<SliderAttachment> depthAtt, feedbackAtt, envAtt;
    std::unique_ptr<SliderAttachment> centerFreqAtt, warmthAtt, hpfAtt;
    std::unique_ptr<SliderAttachment> widthAtt, mixAtt, outputAtt;

    // Cached layout rects for paint()
    juce::Rectangle<int> modeLfoCardRect;
    juce::Rectangle<int> modulationCardRect;
    juce::Rectangle<int> analogToneCardRect;
    juce::Rectangle<int> outputMixCardRect;
    juce::Rectangle<int> voicesLabelRect;
    juce::Rectangle<int> lfoShapeLabelRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NModAudioProcessorEditor)
};

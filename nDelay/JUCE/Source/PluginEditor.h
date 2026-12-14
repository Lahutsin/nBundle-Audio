#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class DelayOledDisplay : public juce::Component
{
public:
    explicit DelayOledDisplay(NDelayAudioProcessor& proc);

    void updateData(const NDelay::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    NDelayAudioProcessor& processor;
    NDelay::MeterSnapshot snap {};
    float animPhase    { 0.0f };
    float smoothDuckGr { 0.0f };
    float smoothWetL   { 0.0f };
    float smoothWetR   { 0.0f };
};

class NDelayAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit NDelayAudioProcessorEditor(NDelayAudioProcessor&);
    ~NDelayAudioProcessorEditor() override;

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
    void handleTapTempo();
    static juce::File getUserPresetDir();

    NDelayAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NDelay::MeterSnapshot currentMeters {};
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
    juce::ToggleButton freezeBtn { "FREEZE" };
    juce::TextButton scaleBtn { "100%" };

    // Upper display & shared MeterBridge
    std::unique_ptr<DelayOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: MODE & TIME
    std::array<juce::TextButton, NDelay::params::kModeCount> modeBtns;
    juce::ToggleButton syncBtn { "SYNC" };
    juce::ToggleButton linkBtn { "LINK" };
    juce::ToggleButton pingPongBtn { "P-PONG" };
    juce::TextButton   tapBtn { "TAP" };
    juce::TextButton   timeModeBtn { "REPITCH" };
    juce::TextButton   tapPatternBtn { "SINGLE" };
    juce::Slider timeLSlider;
    juce::Slider timeRSlider;
    juce::Slider divLSlider;
    juce::Slider divRSlider;
    juce::Slider offsetSlider;

    // Tap tempo history (hi-res ms timestamps)
    std::array<double, 4> tapHistoryMs {};
    int tapCount { 0 };

    // Card 2: FEEDBACK & TONE
    juce::TextButton pitchFbBtn { "PITCH: OFF" };
    juce::Slider feedbackSlider;
    juce::Slider crossFbSlider;
    juce::Slider driveSlider;
    juce::Slider hpfSlider;
    juce::Slider lpfSlider;
    juce::Slider diffusionSlider;

    // Card 3: MOD & DUCKING
    juce::ToggleButton extScBtn { "EXT SC" };
    juce::Slider modRateSlider;
    juce::Slider modDepthSlider;
    juce::Slider duckSlider;
    juce::Slider duckThrSlider;
    juce::Slider duckRelSlider;

    // Card 4: OUTPUT & MIX
    juce::ToggleButton msModeBtn { "L/R" };
    juce::Slider widthSlider;
    juce::Slider outputSlider;
    juce::Slider mixSlider;
    juce::ToggleButton killDryBtn { "KILL DRY" };
    juce::ToggleButton mixLockBtn { "MIX LOCK" };

    // Overlay Preset Browser (added last)
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    juce::String currentUserPresetPath;

    // APVTS attachments
    std::unique_ptr<ButtonAttachment> powerAtt, syncAtt, linkAtt, pingPongAtt, freezeAtt, extScAtt, killDryAtt, mixLockAtt, msModeAtt;
    std::unique_ptr<SliderAttachment> timeLAtt, timeRAtt, divLAtt, divRAtt, offsetAtt;
    std::unique_ptr<SliderAttachment> feedbackAtt, crossFbAtt, driveAtt, hpfAtt, lpfAtt, diffusionAtt;
    std::unique_ptr<SliderAttachment> modRateAtt, modDepthAtt, duckAtt, duckThrAtt, duckRelAtt;
    std::unique_ptr<SliderAttachment> widthAtt, outputAtt, mixAtt;

    // Cached card rects for paint()
    juce::Rectangle<int> modeTimeCardRect;
    juce::Rectangle<int> feedbackToneCardRect;
    juce::Rectangle<int> modDuckCardRect;
    juce::Rectangle<int> outputMixCardRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NDelayAudioProcessorEditor)
};

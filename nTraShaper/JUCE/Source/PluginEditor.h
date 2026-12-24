#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class TraShaperOledDisplay : public juce::Component
{
public:
    explicit TraShaperOledDisplay(NTraShaperAudioProcessor& proc);

    void updateData(const NTraShaper::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    NTraShaperAudioProcessor& processor;
    NTraShaper::MeterSnapshot snap {};
    std::array<NTraShaper::ScopeFrame, NTraShaper::Processor::kScopeSize> scope {};
};

class NTraShaperAudioProcessorEditor : public juce::AudioProcessorEditor,
                                       private juce::Timer
{
public:
    explicit NTraShaperAudioProcessorEditor(NTraShaperAudioProcessor&);
    ~NTraShaperAudioProcessorEditor() override;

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

    NTraShaperAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NTraShaper::MeterSnapshot currentMeters {};
    NTraShaper::MeterSnapshot lastPaintedMeters {};
    int lastModeIdx { -1 };
    int lastChModeIdx { -1 };
    bool lastClipOn { true };
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Header bar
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
    juce::ToggleButton extScBtn { "EXT SC" };
    juce::ToggleButton lookaheadBtn { "LOOK" };
    juce::ToggleButton deltaBtn { "DELTA" };
    juce::ToggleButton clipBtn { "CLIP" };
    juce::ToggleButton autoBtn { "AUTO" };
    juce::TextButton scaleBtn { "100%" };

    // Upper display & metering
    std::unique_ptr<TraShaperOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card rectangles cached for paint()
    juce::Rectangle<int> xoverCardRect;
    std::array<juce::Rectangle<int>, NTraShaper::params::kNumBands> bandCardRects;
    juce::Rectangle<int> outputCardRect;

    // Crossover, Channel Mode & Detection controls
    std::array<juce::TextButton, NTraShaper::params::kModeCount> modeBtns;
    std::array<juce::TextButton, NTraShaper::params::kChannelModeCount> chModeBtns;
    juce::Slider lowXoverSlider;
    juce::Slider highXoverSlider;
    juce::Slider speedSlider;
    juce::Slider sustainSpeedSlider;
    juce::Slider scHpfSlider;
    juce::Slider scLpfSlider;

    // Per-band controls (Low / Mid / High)
    struct BandControls
    {
        juce::Slider attackSlider;
        juce::Slider sustainSlider;
        juce::Slider gainSlider;
        juce::ToggleButton soloBtn { "S" };
        juce::ToggleButton muteBtn { "M" };
        std::array<juce::TextButton, NTraShaper::params::kShapeCount> shapeBtns;

        std::unique_ptr<SliderAttachment> attackAtt;
        std::unique_ptr<SliderAttachment> sustainAtt;
        std::unique_ptr<SliderAttachment> gainAtt;
        std::unique_ptr<ButtonAttachment> soloAtt;
        std::unique_ptr<ButtonAttachment> muteAtt;
    };
    std::array<BandControls, NTraShaper::params::kNumBands> bands;

    // Tone Tilt & Output controls
    juce::Slider attTiltSlider;
    juce::Slider susTiltSlider;
    juce::Slider mixSlider;
    juce::Slider clipCeilingSlider;
    juce::Slider outputSlider;

    // APVTS attachments
    std::unique_ptr<ButtonAttachment> powerAtt, extScAtt, lookaheadAtt, deltaAtt, clipAtt, autoAtt;
    std::unique_ptr<SliderAttachment> lowXoverAtt, highXoverAtt, speedAtt, sustainSpeedAtt, scHpfAtt, scLpfAtt;
    std::unique_ptr<SliderAttachment> attTiltAtt, susTiltAtt, mixAtt, clipCeilingAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NTraShaperAudioProcessorEditor)
};

#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class VerbOledDisplay : public juce::Component
{
public:
    explicit VerbOledDisplay(NVerbAudioProcessor& proc);

    void updateData(const NVerb::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

private:
    enum EqHandle
    {
        kHandleNone = 0,
        kHandleHpf = 1,
        kHandleLowShelf = 2,
        kHandleHighShelf = 3,
        kHandleLpf = 4
    };

    static constexpr float kEqMinDb = -28.0f;
    static constexpr float kEqMaxDb = 12.0f;

    juce::Rectangle<float> getPlotArea() const noexcept;
    float freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> plot) const noexcept;
    float dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept;
    juce::Point<float> getHandlePosition(EqHandle handle, juce::Rectangle<float> plot) const noexcept;
    EqHandle hitTestHandle(juce::Point<float> pos, juce::Rectangle<float> plot) const noexcept;
    const char* getParamIdForHandle(EqHandle handle) const noexcept;
    void updateCursorForHandle(EqHandle handle);

    NVerbAudioProcessor& processor;
    NVerb::MeterSnapshot latestMeters {};
    std::array<float, NVerb::Processor::kHistorySize> tailHistory {};
    std::array<float, NVerb::Processor::kHistorySize> duckHistory {};

    mutable NVerb::Processor::TailResponseModel cachedResponseModel;
    mutable float cachedHpfHz { -1.0f };
    mutable float cachedLpfHz { -1.0f };
    mutable float cachedLowShelfDb { -999.0f };
    mutable float cachedHighShelfDb { -999.0f };
    mutable float cachedDampHz { -1.0f };
    mutable float cachedSr { -1.0f };
    void ensureResponseModelCurrent() const noexcept;

    EqHandle hoverHandle { kHandleNone };
    EqHandle activeHandle { kHandleNone };
    juce::RangedAudioParameter* activeParam { nullptr };
    float dragStartY { 0.0f };
    float dragStartPlain { 0.0f };
};

class VerbMeterBridge : public juce::Component
{
public:
    void setMeters(const NVerb::MeterSnapshot& m);
    void paint(juce::Graphics& g) override;

private:
    void drawLevelBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb);
    void drawGrBar(juce::Graphics& g, juce::Rectangle<float> r, float grDb, float maxGrDb);

    NVerb::MeterSnapshot snap {};
    float peakInL  { -72.0f }, peakInR  { -72.0f };
    float peakOutL { -72.0f }, peakOutR { -72.0f };
};

class NVerbAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit NVerbAudioProcessorEditor(NVerbAudioProcessor&);
    ~NVerbAudioProcessorEditor() override;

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
    static juce::String fmtSec(double sec);
    static juce::String fmtHz(double hz);

    NVerbAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NVerb::MeterSnapshot currentMeters {};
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
    juce::TextButton scaleBtn { "100%" };

    // Middle Row
    std::array<juce::TextButton, NVerb::params::kModeCount> modeBtns;
    std::unique_ptr<VerbOledDisplay> oledDisplay;
    VerbMeterBridge meterBridge;

    // Bottom Row: Main Space
    juce::Slider decaySlider;
    juce::Slider preDelaySlider;
    juce::ToggleButton preDelaySyncBtn { "SYNC" };
    juce::Slider sizeSlider;
    juce::Slider diffusionSlider;
    juce::Slider dampFreqSlider;
    juce::Slider erLevelSlider;
    juce::Slider bassMultSlider;
    juce::Slider highMultSlider;

    // Bottom Row: Mod & Ducking
    juce::Slider modRateSlider;
    juce::Slider modDepthSlider;
    juce::Slider duckAmountSlider;
    juce::Slider duckReleaseSlider;
    juce::ToggleButton extScBtn { "EXT SC" };

    // Bottom Row: Tail EQ
    juce::Slider hpfFreqSlider;
    juce::Slider lpfFreqSlider;
    juce::Slider lowShelfSlider;
    juce::Slider highShelfSlider;

    // Bottom Row: Output & Mix
    juce::Slider widthSlider;
    juce::Slider outputGainSlider;
    juce::Slider mixSlider;

    // Attachments
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    // Card bounds for painting
    juce::Rectangle<int> modeCardBounds;
    juce::Rectangle<int> oledBounds;
    juce::Rectangle<int> meterCardBounds;
    juce::Rectangle<int> spaceCardBounds;
    juce::Rectangle<int> modDuckCardBounds;
    juce::Rectangle<int> tailEqCardBounds;
    juce::Rectangle<int> outputCardBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NVerbAudioProcessorEditor)
};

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

class MultibandCurveOled : public juce::Component,
                           public juce::SettableTooltipClient
{
public:
    explicit MultibandCurveOled(NMBDuckAudioProcessor& proc);

    void setSelectedBand(int bandIdx);
    int getSelectedBand() const noexcept { return selectedBand; }
    void updateMeters(const NMBDuck::MeterSnapshot& snap);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> getPlotArea() const noexcept;
    juce::Point<float> curveToScreen(float x, float y, juce::Rectangle<float> plot) const noexcept;
    juce::Point<float> screenToCurve(juce::Point<float> pt, juce::Rectangle<float> plot) const noexcept;
    int hitTestPoint(juce::Point<float> pos, juce::Rectangle<float> plot) const;
    int hitTestTension(juce::Point<float> pos, juce::Rectangle<float> plot) const;
    void showContextMenu();

    NMBDuckAudioProcessor& processor;
    int selectedBand { 0 };
    NMBDuck::MeterSnapshot meters {};
    int dragPointIdx { -1 };
    int dragTensionSeg { -1 };
    float dragStartY { 0.0f };
    float dragStartTension { 0.0f };
};

class NMBDuckAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit NMBDuckAudioProcessorEditor(NMBDuckAudioProcessor&);
    ~NMBDuckAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void selectBand(int bandIdx);
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void timerCallback() override;
    void rebindSelectedBandControls();
    void updatePresetDisplay();
    void applyUiScale(int newIdx);
    void savePresetDialog();
    static juce::File getUserPresetDir();
    void setupKnob(juce::Slider& s, const juce::String& name, const juce::String& accentHex, const juce::String& tip);

    NMBDuckAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };

    static constexpr int kBaseW = 940;
    static constexpr int kBaseH = 580;
    static constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
    int scaleIndex { 1 };
    int selectedBand { 0 };
    NMBDuck::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Header
    juce::ToggleButton powerBtn { "PWR" };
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
    juce::ToggleButton deltaBtn { "DELTA" };
    juce::ToggleButton scListenBtn { "SC" };
    juce::TextButton scaleBtn { "100%" };

    // Main OLED + Meters
    MultibandCurveOled curveOled;
    nbundle::MeterBridge meterBridge;

    // 3 Band Selector Cards
    std::array<juce::TextButton, 3> bandSelectBtns;
    std::array<juce::ToggleButton, 3> bandSoloBtns;
    std::array<juce::ToggleButton, 3> bandBypassBtns;
    std::array<std::unique_ptr<ButtonAtt>, 3> bandSoloAtts;
    std::array<std::unique_ptr<ButtonAtt>, 3> bandBypassAtts;

    // Selected Band Controls
    juce::Slider bandDepthSlider, bandOffsetSlider, bandSmoothSlider, bandGainSlider;
    juce::ToggleButton bandRateLinkBtn { "LINK" };
    juce::ComboBox bandRateCombo;
    std::array<juce::TextButton, 3> bandChBtns;
    juce::Slider xoverLowSlider, xoverHighSlider;

    std::unique_ptr<SliderAtt> bandDepthAtt, bandOffsetAtt, bandSmoothAtt, bandGainAtt;
    std::unique_ptr<ButtonAtt> bandRateLinkAtt;
    std::unique_ptr<ComboAtt> bandRateAtt;
    std::unique_ptr<SliderAtt> xoverLowAtt, xoverHighAtt;

    // Global Trigger, Sidechain & Master Controls
    std::array<juce::TextButton, 4> triggerModeBtns;
    juce::ComboBox globalRateCombo;
    juce::Slider fadeSlider, scThreshSlider, scHoldSlider, lookaheadSlider, envRelSlider;
    juce::ToggleButton bassMonoBtn { "BASS MONO" };
    juce::Slider bassMonoFreqSlider, mixSlider, outputSlider;

    std::unique_ptr<ButtonAtt> powerAtt, deltaAtt, scListenAtt, bassMonoAtt;
    std::unique_ptr<ComboAtt> globalRateAtt;
    std::unique_ptr<SliderAtt> fadeAtt, scThreshAtt, scHoldAtt, lookaheadAtt, envRelAtt;
    std::unique_ptr<SliderAtt> bassMonoFreqAtt, mixAtt, outputAtt;

    juce::Rectangle<int> bandCardRect;
    juce::Rectangle<int> globalCardRect;
    std::array<juce::Rectangle<int>, 3> bandStripRects;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NMBDuckAudioProcessorEditor)
};

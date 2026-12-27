#pragma once

#include <array>
#include <functional>
#include <memory>
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundleTubePanel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class MultibandOledDisplay : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    explicit MultibandOledDisplay(NMBCompAudioProcessor& proc);
    ~MultibandOledDisplay() override;

    void setSelectedBand(int bandIdx);
    int getSelectedBand() const noexcept { return selectedBand; }
    void updateData(const NMBComp::MeterSnapshot& meters);

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override;

    std::function<void(int)> onBandSelected;

private:
    enum class DragTarget
    {
        None,
        Xover1,
        Xover2,
        Xover3,
        BandThresh,
        BandMakeup
    };

    static constexpr int kFftOrder = 11; // 2048-pt FFT
    static constexpr int kFftSize = 1 << kFftOrder;
    static constexpr int kSpecBins = 160;

    juce::Rectangle<float> getPlotArea() const noexcept;
    float freqToX(float hz, juce::Rectangle<float> plot) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> plot) const noexcept;
    float gainDbToY(float db, juce::Rectangle<float> plot) const noexcept;
    float yToGainDb(float y, juce::Rectangle<float> plot) const noexcept;
    float levelDbToY(float db, juce::Rectangle<float> plot) const noexcept;
    float yToLevelDb(float y, juce::Rectangle<float> plot) const noexcept;

    void computeSpectrum(const std::array<float, kFftSize>& timeBuf,
                         std::array<float, kSpecBins>& smoothedDb) noexcept;
    DragTarget hitTestTarget(const juce::MouseEvent& e, int& hitBandOut) const noexcept;
    void getBandBoundsX(juce::Rectangle<float> plot, std::array<float, 5>& edgesOut) const noexcept;

    NMBCompAudioProcessor& processor;
    NMBComp::MeterSnapshot latestMeters {};
    int selectedBand { 0 };

    juce::dsp::FFT fft { kFftOrder };
    std::array<float, kFftSize> hannWindow {};
    std::array<float, kFftSize * 2> fftWork {};
    std::array<float, kFftSize> preTime {};
    std::array<float, kFftSize> postTime {};
    std::array<float, kSpecBins> preSpecDb {};
    std::array<float, kSpecBins> postSpecDb {};

    DragTarget dragTarget { DragTarget::None };
    DragTarget hoverTarget { DragTarget::None };
    juce::RangedAudioParameter* activeDragParam { nullptr };
};

class BandStripWidget : public juce::Component
{
public:
    BandStripWidget(NMBCompAudioProcessor& proc, int bandIndexIn);

    void setSelected(bool sel);
    void setFreqRangeText(const juce::String& txt);
    void setDynGainDb(float db);
    void refreshFromState();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;

    std::function<void(int)> onSelect;

private:
    NMBCompAudioProcessor& processor;
    int bandIndex { 0 };
    bool selected { false };
    juce::String freqRangeText;
    float dynGainDb { 0.0f };
    int tubeMode = 0;
    juce::Colour bandColour;
    juce::String bandAccentHex;

    juce::ToggleButton soloBtn { "S" };
    juce::ToggleButton bypassBtn { "B" };
    juce::TextButton modeBtn { "ST" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> soloAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt;
};

class NMBCompAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit NMBCompAudioProcessorEditor(NMBCompAudioProcessor&);
    ~NMBCompAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void selectBand(int bandIdx);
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

    NMBCompAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    nbundle::tube::Panel tubePanel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    int selectedBand { 0 };
    NMBComp::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::array<double, 20> lastUiState {};
    bool uiStateInitialized { false };

    // Header Bar (46 px)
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
    juce::TextButton phaseModeBtn { "MIN" };
    juce::ToggleButton deltaBtn { "DELTA" };
    juce::ToggleButton autoGainBtn { "AUTO" };
    juce::ToggleButton extScBtn { "EXT SC" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<MultibandOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Band Strip Selector (4 bands)
    std::array<std::unique_ptr<BandStripWidget>, NMBComp::params::kNumBands> bandStrips;

    // Left Card: Selected Band Dynamics Controls
    std::array<juce::TextButton, NMBComp::params::kBandModeCount> bandModeBtns;
    juce::Slider bandThreshSlider;
    juce::Slider bandRatioSlider;
    juce::Slider bandKneeSlider;
    juce::Slider bandRangeSlider;
    juce::Slider bandMakeupSlider;
    juce::Slider bandAttackSlider;
    juce::Slider bandReleaseSlider;
    juce::Slider bandUpThreshSlider;
    juce::Slider bandUpAmountSlider;

    std::unique_ptr<SliderAttachment> bandThreshAtt;
    std::unique_ptr<SliderAttachment> bandRatioAtt;
    std::unique_ptr<SliderAttachment> bandKneeAtt;
    std::unique_ptr<SliderAttachment> bandRangeAtt;
    std::unique_ptr<SliderAttachment> bandMakeupAtt;
    std::unique_ptr<SliderAttachment> bandAttackAtt;
    std::unique_ptr<SliderAttachment> bandReleaseAtt;
    std::unique_ptr<SliderAttachment> bandUpThreshAtt;
    std::unique_ptr<SliderAttachment> bandUpAmountAtt;

    // Right Card: Global / OTT / Mastering Controls
    juce::ToggleButton autoRelBtn { "AUTO REL" };
    juce::Slider ottSlider;
    juce::Slider lookaheadSlider;
    juce::Slider stereoLinkSlider;
    juce::Slider inGainSlider;
    juce::Slider mixSlider;
    juce::Slider outGainSlider;

    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> deltaAtt;
    std::unique_ptr<ButtonAttachment> autoGainAtt;
    std::unique_ptr<ButtonAttachment> extScAtt;
    std::unique_ptr<ButtonAttachment> autoRelAtt;

    std::unique_ptr<SliderAttachment> ottAtt;
    std::unique_ptr<SliderAttachment> lookaheadAtt;
    std::unique_ptr<SliderAttachment> stereoLinkAtt;
    std::unique_ptr<SliderAttachment> inGainAtt;
    std::unique_ptr<SliderAttachment> mixAtt;
    std::unique_ptr<SliderAttachment> outGainAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NMBCompAudioProcessorEditor)
};

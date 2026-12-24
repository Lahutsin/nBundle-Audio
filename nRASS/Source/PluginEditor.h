#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class RassOledDisplay : public juce::Component
{
public:
    explicit RassOledDisplay(NRassAudioProcessor& proc);

    void updateData(const NRass::AnalysisSnapshot& snap);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void setPreviewHover(float normPlotX);

private:
    void rebuildXCoords();
    void updateSpectroImage();
    void paintMixSpectrum(juce::Graphics& g, juce::Rectangle<float> area);
    void paintTransferFunction(juce::Graphics& g, juce::Rectangle<float> area);
    void paintRtaAndSpectro(juce::Graphics& g, juce::Rectangle<float> area);
    void paintLiveIrAndEtc(juce::Graphics& g, juce::Rectangle<float> area);
    void paintSplAndLeq(juce::Graphics& g, juce::Rectangle<float> area);
    void drawFreqGrid(juce::Graphics& g, juce::Rectangle<float> r, bool drawLabels) const;

    static juce::Colour heatColour(uint8_t val) noexcept;
    static juce::String freqToNoteName(double hz);

    NRassAudioProcessor& processor;
    NRass::AnalysisSnapshot latest {};
    std::array<float, NRass::kNumFreqBins> binNormX {};
    std::array<uint8_t, NRass::kSpectroHistory * NRass::kSpectroCols> spectroRaw {};
    int spectroWriteRow { 0 };
    int lastPaintedSpectroRow { -1 };
    juce::Image spectroImage;

    std::array<juce::TextButton, NRass::params::kViewModeCount> viewTabs;
    juce::Point<float> hoverPos { -1.0f, -1.0f };
    bool hoverActive { false };
};

class NRassAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit NRassAudioProcessorEditor(NRassAudioProcessor&);
    ~NRassAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }
    void setPreviewHover(float normPlotX) { if (oledDisplay) oledDisplay->setPreviewHover(normPlotX); }
    void openPresetBrowser() { if (presetBrowser) presetBrowser->open(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void updatePresetDisplay();
    void refreshControlStates();
    static juce::File getUserPresetDir();

    NRassAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NRass::AnalysisSnapshot currentSnap {};
    std::unique_ptr<juce::FileChooser> fileChooser;
    int nextCaptureSlot { 0 };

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

    juce::TextButton findDelayBtn { "FIND DELAY" };
    juce::TextButton captureBtn { "CAPTURE" };
    juce::ToggleButton freezeBtn { "FREEZE" };
    juce::TextButton clearBtn { "CLEAR" };
    juce::ToggleButton autoNormBtn { "NORM 0dB" };
    juce::ToggleButton delayTrackBtn { "TRACK" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<RassOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Input Routing & Delay Finder
    std::array<juce::TextButton, NRass::params::kRouteModeCount> routeBtns;
    juce::TextButton linkBusBtn { "BUS A" };
    juce::ToggleButton invertMeasBtn { "INV 180" };
    juce::TextButton magRangeBtn { "+/-18 dB" };
    juce::TextButton zeroDelayBtn { "ZERO dT" };
    juce::Slider refDelaySlider;
    juce::Slider fineSamplesSlider;

    // Card 2: Multi-Res FFT, Averaging & Traces
    std::array<juce::TextButton, NRass::params::kSmoothOctCount> smoothBtns;
    juce::TextButton avgModeBtn { "COMPLEX" };
    juce::ToggleButton cohWeightBtn { "COH WT" };
    std::array<juce::TextButton, NRass::kMaxTraces> traceBtns;
    juce::TextButton clrTracesBtn { "CLR" };
    juce::Slider avgTimeSlider;
    juce::Slider cohBlankSlider;
    juce::Slider rtaTiltSlider;

    // Card 3: Signal Generator & SPL Cal
    std::array<juce::TextButton, NRass::params::kGenModeCount> genBtns;
    juce::ToggleButton genToRefBtn { "GEN->REF" };
    std::array<juce::TextButton, NRass::params::kSplWeightCount> splWeightBtns;
    juce::Slider genLevelSlider;
    juce::Slider genFreqSlider;
    juce::Slider splCalSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> autoNormAtt;
    std::unique_ptr<ButtonAttachment> delayTrackAtt;
    std::unique_ptr<ButtonAttachment> invertMeasAtt;
    std::unique_ptr<ButtonAttachment> cohWeightAtt;
    std::unique_ptr<ButtonAttachment> genToRefAtt;

    std::unique_ptr<SliderAttachment> refDelayAtt;
    std::unique_ptr<SliderAttachment> fineSamplesAtt;
    std::unique_ptr<SliderAttachment> avgTimeAtt;
    std::unique_ptr<SliderAttachment> cohBlankAtt;
    std::unique_ptr<SliderAttachment> rtaTiltAtt;
    std::unique_ptr<SliderAttachment> genLevelAtt;
    std::unique_ptr<SliderAttachment> genFreqAtt;
    std::unique_ptr<SliderAttachment> splCalAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NRassAudioProcessorEditor)
};

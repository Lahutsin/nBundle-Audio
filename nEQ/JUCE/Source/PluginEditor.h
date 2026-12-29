#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class NEQLookAndFeel : public nbundle::LookAndFeel
{
public:
    NEQLookAndFeel() = default;
};

class EqOledDisplay : public juce::Component,
                      public juce::SettableTooltipClient
{
public:
    EqOledDisplay(NEQAudioProcessor& proc, std::function<int()> getEditPathFn);
    ~EqOledDisplay() override;

    void updateData(const NEQ::MeterSnapshot& meters);
    void setShowRta(bool show) { showRta = show; repaint(); }
    bool isShowingRta() const noexcept { return showRta; }
    void setShowHub(bool show) { showHub = show; repaint(); }
    bool isShowingHub() const noexcept { return showHub; }

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    float freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> plot) const noexcept;
    float dbToY(float db, juce::Rectangle<float> plot) const noexcept;
    float yToDb(float y, juce::Rectangle<float> plot) const noexcept;
    juce::Rectangle<float> getPlotArea() const noexcept;
    int hitTestBand(juce::Point<float> pos, juce::Rectangle<float> plot) const noexcept;
    void setBandParam(int pathIdx, int bandIdx, float freqHz, float gainDb);
    void adjustBandQOrDyn(int pathIdx, int bandIdx, float delta, bool adjustDyn);
    void toggleBandEnable(int pathIdx, int bandIdx);
    void showExtraBandMenu(int extraIdx);
    double computeExtraBandsMagDb(double freqHz, double sr) const noexcept;

    NEQAudioProcessor& processor;
    std::function<int()> getEditPath;

    NEQ::MeterSnapshot latestMeters {};
    bool showRta { true };
    bool showHub { false };
    int hubCompareSlot { -1 };
    int draggedBand { -1 };       // 0..3 = classic, 4..19 = extraBands[0..15]
    int hoveredBand { -1 };
    std::array<float, NEQ::kHubSpecBands> collisionData {};
    std::vector<NEQ::InstanceInfo> cachedInstances;
    juce::RangedAudioParameter* draggedFreqParam { nullptr };
    juce::RangedAudioParameter* draggedGainParam { nullptr };

    juce::dsp::FFT rtaFft { NEQ::Processor::kRtaFftOrder };
    juce::dsp::WindowingFunction<float> rtaWindow { NEQ::Processor::kRtaFftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, NEQ::Processor::kRtaFftSize> preRaw {};
    std::array<float, NEQ::Processor::kRtaFftSize> postRaw {};
    std::array<float, NEQ::Processor::kRtaFftSize * 2> fftWork {};
    std::array<float, NEQ::Processor::kRtaFftSize / 2> preSpectrumDb {};
    std::array<float, NEQ::Processor::kRtaFftSize / 2> postSpectrumDb {};
};

class StereoLedMeter : public juce::Component
{
public:
    void setLevels(float inL, float inR, float outL, float outR);
    void paint(juce::Graphics& g) override;

private:
    void drawBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb);

    float inDbL { -60.0f }, inDbR { -60.0f };
    float outDbL { -60.0f }, outDbR { -60.0f };
    float peakInL { -60.0f }, peakInR { -60.0f };
    float peakOutL { -60.0f }, peakOutR { -60.0f };
};

class NEQAudioProcessorEditor : public juce::AudioProcessorEditor,
                                private juce::Timer
{
public:
    explicit NEQAudioProcessorEditor(NEQAudioProcessor&);
    ~NEQAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct BandControls
    {
        juce::ToggleButton enableButton;
        juce::ToggleButton bellButton; // Used on LF & HF
        juce::TextButton soloButton { "S" };
        juce::TextButton placeButton { "ST" };
        juce::Slider gainSlider;
        juce::Slider freqSlider;
        juce::Slider qSlider;          // Used on all 4 bands (LF, LMF, HMF, HF)
        juce::Slider dynThreshSlider;
        juce::Slider dynRangeSlider;
    };

    void timerCallback() override;
    void configureRotary(juce::Slider& s, const juce::String& accentHex, bool bipolar = false, double defaultVal = 0.0);
    void rebuildPathAttachments();
    void applyUiScale(int scaleIndex, bool persist = true);
    void savePresetDialog();
    void updatePresetDisplay();
    static juce::File getUserPresetDir();
    void refreshHeaderState();
    void drawBandCard(juce::Graphics& g, juce::Rectangle<int> area, int bandIndex, const juce::String& title,
                      juce::Colour accent, float dynGainDb);
    void drawKnobReadout(juce::Graphics& g, const juce::Slider& s, const juce::String& label, const juce::String& valueText);

    static juce::String fmtFreq(double hz);
    static juce::String fmtDb(double db, bool showPlus = true);
    static juce::String fmtQ(double q);
    static juce::String fmtPct(double pct);

    NEQAudioProcessor& processor;
    NEQLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int activeEditPath { 0 }; // 0 = L/M, 1 = R/S
    int scaleIndex { 1 };     // 0=75%, 1=100%, 2=125%, 3=150%
    NEQ::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Header bar controls
    juce::ToggleButton powerButton;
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
    juce::ToggleButton deltaBtn { "DELTA" };
    juce::ToggleButton clipBtn { "CLIP" };
    juce::TextButton phaseBtn { "MIN" };
    juce::TextButton linResBtn { "MED" };
    juce::TextButton osBtn { "2x" };
    juce::TextButton scaleBtn { "100%" };

    // OLED Display & Pro-Q 4 Toolbar (MATCH / HUB / SPEC / RTA) & Meters
    std::unique_ptr<EqOledDisplay> oledDisplay;
    juce::TextButton matchBtn { "MATCH" };
    juce::TextButton hubToggleBtn { "HUB" };
    juce::TextButton specToggleBtn { "SPEC" };
    juce::TextButton rtaToggleBtn { "RTA" };
    StereoLedMeter ledMeter;

    // Floating Spectral Dynamics drawer controls (shown when SPEC toggled on)
    juce::Slider specDepthSlider;
    juce::Slider specThreshSlider;
    juce::Slider specLowHzSlider;
    juce::Slider specHighHzSlider;
    bool showSpecDrawer { false };
    void showEqMatchMenu();

    // Right Deck: Topology & Global Controls
    std::array<juce::TextButton, NEQ::params::kEqModelCount> modelButtons;
    juce::ToggleButton msModeBtn { "M/S" };
    juce::ToggleButton linkBtn { "LINK" };
    juce::ToggleButton autoGainBtn { "AUTO" };
    juce::ToggleButton blackBtn { "BLK" };
    juce::TextButton pathABtn { "L" };
    juce::TextButton pathBBtn { "R" };

    juce::Slider inputGainSlider;
    juce::Slider outputGainSlider;
    juce::Slider driveSlider;
    juce::Slider widthSlider;

    // End Filters (HPF / LPF)
    juce::ToggleButton hpfEnableBtn { "HPF" };
    juce::Slider hpfFreqSlider;
    juce::TextButton hpfSlopeBtn { "12 dB" };

    juce::ToggleButton lpfEnableBtn { "LPF" };
    juce::Slider lpfFreqSlider;
    juce::TextButton lpfSlopeBtn { "12 dB" };

    // 4 Parametric + Dynamic EQ Bands
    std::array<BandControls, NEQ::params::bandCount> bands;

    // Attachments
    std::vector<std::unique_ptr<SliderAttachment>> globalSliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> globalButtonAttachments;
    std::vector<std::unique_ptr<SliderAttachment>> pathSliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> pathButtonAttachments;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NEQAudioProcessorEditor)
};

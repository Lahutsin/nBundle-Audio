#pragma once

#include <array>
#include <memory>
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class NStripLookAndFeel : public juce::LookAndFeel_V4
{
public:
    NStripLookAndFeel();

    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider&) override;

    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    void drawToggleButton(juce::Graphics&, juce::ToggleButton&,
                          bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
};

class StripOledDisplay : public juce::Component
{
public:
    enum ViewMode { viewEqRta = 0, viewPreamp = 1, viewDynamics = 2 };

    explicit StripOledDisplay(NStripAudioProcessor& proc);

    void setViewMode(ViewMode m) { viewMode = m; repaint(); }
    ViewMode getViewMode() const noexcept { return viewMode; }
    void updateData(const NStrip::MeterSnapshot& meters);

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

    void paintEqRta(juce::Graphics& g, juce::Rectangle<float> plot);
    void paintPreampTransfer(juce::Graphics& g, juce::Rectangle<float> plot);
    void paintDynamicsHistory(juce::Graphics& g, juce::Rectangle<float> plot);

    NStripAudioProcessor& processor;
    ViewMode viewMode { viewEqRta };
    NStrip::MeterSnapshot latestMeters {};
    int draggedBand { -1 };

    juce::dsp::FFT rtaFft { NStrip::Processor::kRtaFftOrder };
    juce::dsp::WindowingFunction<float> rtaWindow { NStrip::Processor::kRtaFftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, NStrip::Processor::kRtaFftSize> preRaw {};
    std::array<float, NStrip::Processor::kRtaFftSize> postRaw {};
    std::array<float, NStrip::Processor::kRtaFftSize * 2> fftWork {};
    std::array<float, NStrip::Processor::kRtaFftSize / 2> preSpectrumDb {};
    std::array<float, NStrip::Processor::kRtaFftSize / 2> postSpectrumDb {};

    std::array<float, NStrip::Processor::kHistorySize> compHistory {};
    std::array<float, NStrip::Processor::kHistorySize> gateHistory {};
};

class ConsoleMeterBridge : public juce::Component
{
public:
    void setMeters(const NStrip::MeterSnapshot& m);
    void paint(juce::Graphics& g) override;

private:
    void drawLevelBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb);
    void drawGrBar(juce::Graphics& g, juce::Rectangle<float> r, float grDb, float maxGrDb, juce::Colour colour);

    NStrip::MeterSnapshot snap {};
    float peakInL { -60.0f }, peakInR { -60.0f };
    float peakOutL { -60.0f }, peakOutR { -60.0f };
};

class NStripAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit NStripAudioProcessorEditor(NStripAudioProcessor&);
    ~NStripAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void configureRotary(juce::Slider& s, const juce::String& accentHex, bool bipolar = false, double defaultVal = 0.0);
    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void updatePresetDisplay();
    static juce::File getUserPresetDir();
    void refreshControlStates();

    void drawCard(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title,
                  juce::Colour topAccent = juce::Colour(0xff2c3340));
    void drawKnobReadout(juce::Graphics& g, const juce::Slider& s, const juce::String& label, const juce::String& valueText);

    static juce::String fmtFreq(double hz);
    static juce::String fmtDb(double db, bool showPlus = true);
    static juce::String fmtMs(double ms);
    static juce::String fmtQ(double q);
    static juce::String fmtRatio(double r);
    static juce::String fmtPct(double pct);

    NStripAudioProcessor& processor;
    NStripLookAndFeel lookAndFeel;
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NStrip::MeterSnapshot currentMeters {};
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
    juce::ToggleButton scListenBtn { "SC LISTEN" };
    juce::ToggleButton deltaBtn { "DELTA" };
    juce::ToggleButton clipBtn { "CLIP" };
    juce::ToggleButton autoGainBtn { "AUTO" };
    juce::TextButton osBtn { "2x" };
    juce::TextButton scaleBtn { "100%" };

    // OLED Display & Mode Buttons
    std::unique_ptr<StripOledDisplay> oledDisplay;
    juce::TextButton oledEqBtn { "EQ / RTA" };
    juce::TextButton oledPreBtn { "PREAMP" };
    juce::TextButton oledDynBtn { "DYN" };
    ConsoleMeterBridge meterBridge;

    // Module 1: Preamp
    juce::ToggleButton preInBtn { "ON" };
    juce::ToggleButton preLineBtn { "LINE" };
    std::array<juce::TextButton, NStrip::params::kPreModelCount> preModelBtns;
    juce::Slider preGainSlider;
    juce::Slider preDriveSlider;
    juce::Slider preHarmSlider;
    juce::TextButton preImpBtn { "1.2 k" };
    juce::ToggleButton preAutoTrimBtn { "TRIM" };
    juce::ToggleButton prePadBtn { "-20" };
    juce::ToggleButton prePhaseBtn { "INV" };

    // Routing & Master Bus
    juce::ToggleButton eqPreDynBtn { "EQ PRE" };
    juce::ToggleButton filtToScBtn { "FLT SC" };
    juce::ToggleButton eqToScBtn { "EQ SC" };
    juce::ToggleButton extScBtn { "EXT SC" };
    juce::ToggleButton msModeBtn { "M/S" };
    juce::ToggleButton analogBtn { "ANALOG" };
    juce::Slider outGainSlider;
    juce::Slider outDriveSlider;
    juce::Slider widthSlider;
    juce::Slider globalMixSlider;

    // Module 2: Input Filters
    juce::ToggleButton hpfEnableBtn { "HPF" };
    juce::TextButton hpfSlopeBtn { "18 dB" };
    juce::Slider hpfFreqSlider;
    juce::ToggleButton lpfEnableBtn { "LPF" };
    juce::TextButton lpfSlopeBtn { "12 dB" };
    juce::Slider lpfFreqSlider;

    // Module 3: Compressor
    juce::ToggleButton compInBtn { "ON" };
    std::array<juce::TextButton, NStrip::params::kCompModeCount> compModeBtns;
    juce::ToggleButton compDetRmsBtn { "PEAK" };
    juce::TextButton compScTiltBtn { "SC: FLT" };
    juce::ToggleButton compFastBtn { "FAST" };
    juce::ToggleButton compAutoRelBtn { "AUTO" };
    juce::Slider compThreshSlider;
    juce::Slider compRatioSlider;
    juce::Slider compAttackSlider;
    juce::Slider compReleaseSlider;
    juce::Slider compKneeSlider;
    juce::Slider compMakeupSlider;
    juce::Slider compScHpfSlider;
    juce::Slider compMixSlider;

    // Module 4: Gate / Expander
    juce::ToggleButton gateInBtn { "ON" };
    juce::ToggleButton gateExpBtn { "EXP" };
    juce::TextButton gateExpRatioBtn { "2:1" };
    juce::ToggleButton gateInvBtn { "DUCK" };
    juce::Slider gateThreshSlider;
    juce::Slider gateRangeSlider;
    juce::Slider gateAttackSlider;
    juce::Slider gateLookaheadSlider;
    juce::Slider gateHoldSlider;
    juce::Slider gateReleaseSlider;
    juce::Slider gateHysteresisSlider;

    // Module 5: 4-Band Console EQ
    juce::ToggleButton eqInBtn { "ON" };
    std::array<juce::TextButton, NStrip::params::kEqVoicingCount> eqVoicingBtns;
    juce::Slider eqScaleSlider;
    juce::Slider eqAirSlider;

    juce::ToggleButton lfEnableBtn { "ON" };
    juce::ToggleButton lfBellBtn { "BELL" };
    juce::TextButton lfPlaceBtn { "ST" };
    juce::Slider lfGainSlider;
    juce::Slider lfFreqSlider;
    juce::Slider lfDynThreshSlider;
    juce::Slider lfDynRangeSlider;

    juce::ToggleButton lmfEnableBtn { "ON" };
    juce::TextButton lmfPlaceBtn { "ST" };
    juce::Slider lmfGainSlider;
    juce::Slider lmfFreqSlider;
    juce::Slider lmfQSlider;
    juce::Slider lmfDynThreshSlider;
    juce::Slider lmfDynRangeSlider;

    juce::ToggleButton hmfEnableBtn { "ON" };
    juce::TextButton hmfPlaceBtn { "ST" };
    juce::Slider hmfGainSlider;
    juce::Slider hmfFreqSlider;
    juce::Slider hmfQSlider;
    juce::Slider hmfDynThreshSlider;
    juce::Slider hmfDynRangeSlider;

    juce::ToggleButton hfEnableBtn { "ON" };
    juce::ToggleButton hfBellBtn { "BELL" };
    juce::TextButton hfPlaceBtn { "ST" };
    juce::Slider hfGainSlider;
    juce::Slider hfFreqSlider;
    juce::Slider hfDynThreshSlider;
    juce::Slider hfDynRangeSlider;

    // Attachments
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    // Cached card rectangles for painting
    juce::Rectangle<int> preampCard, oledCard, routingCard, meterCard;
    juce::Rectangle<int> filterCard, compCard, gateCard;
    juce::Rectangle<int> eqMasterCard;
    std::array<juce::Rectangle<int>, 4> eqBandCards;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NStripAudioProcessorEditor)
};

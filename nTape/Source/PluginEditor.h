#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class TapeOledDisplay : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    explicit TapeOledDisplay(NTapeAudioProcessor& proc);

    void updateData(const NTape::TapeTelemetry& tel, const NTape::ScopeSnapshot& scope, float dtSec);

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override;

private:
    enum class DragTarget { None, Hpf, Lpf };

    juce::Rectangle<float> getPlotRect() const noexcept;
    float freqToX(float hz, const juce::Rectangle<float>& plot) const noexcept;
    float xToFreq(float x, const juce::Rectangle<float>& plot) const noexcept;
    float dbToY(float db, const juce::Rectangle<float>& plot) const noexcept;
    juce::Point<float> getHpfHandlePos(const juce::Rectangle<float>& plot) const noexcept;
    juce::Point<float> getLpfHandlePos(const juce::Rectangle<float>& plot) const noexcept;

    void drawTapeReel(juce::Graphics& g, juce::Point<float> centre, float radius,
                      float angleRad, float tapeFillFrac, bool active) const;

    NTapeAudioProcessor& processor;
    NTape::TapeTelemetry telemetry {};
    NTape::ScopeSnapshot scope {};

    float reelAngleL { 0.0f };
    float reelAngleR { 0.85f };
    float reelSpeedSmoothed { 1.0f };

    DragTarget dragTarget { DragTarget::None };
    DragTarget hoverTarget { DragTarget::None };
};

class NTapeAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit NTapeAudioProcessorEditor(NTapeAudioProcessor&);
    ~NTapeAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment   = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment   = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void timerCallback() override;
    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void updatePresetDisplay();
    void refreshControlStates();
    static juce::File getUserPresetDir();

    NTapeAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };

    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    double lastFrameTimeMs { 0.0 };
    NTape::TapeTelemetry currentTelemetry {};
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
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<TapeOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Layout rects cached for paint()
    std::array<juce::Rectangle<int>, 6> stripCards;
    juce::Rectangle<int> masterCard;
    juce::Rectangle<int> osBadgeRect;

    // Module 1: NOISE & VINYL
    juce::ToggleButton noiseOnBtn { "ON" };
    juce::ComboBox noiseTypeBox;
    juce::Slider noiseLevelSlider, noiseFollowSlider, noiseToneSlider;

    // Module 2: WOBBLE
    juce::ToggleButton wobbleOnBtn { "ON" };
    juce::Slider wowDepthSlider, wowRateSlider, flutterDepthSlider, flutterRateSlider, wobbleStereoSlider;

    // Module 3: DISTORT
    juce::ToggleButton satOnBtn { "ON" };
    juce::ComboBox satModelBox;
    juce::Slider satDriveSlider, satBiasSlider, satFocusSlider;

    // Module 4: DIGITAL
    juce::ToggleButton digitalOnBtn { "ON" };
    juce::Slider bitDepthSlider, srReduceSlider, crushSmoothSlider;

    // Module 5: MAGNETIC
    juce::ToggleButton magOnBtn { "ON" };
    juce::Slider wearSlider, dropoutsSlider, stereoWearSlider;

    // Module 6: SPACE
    juce::ToggleButton spaceOnBtn { "ON" };
    juce::Slider spaceDecaySlider, spaceMixSlider;

    // Master Strip (Magnitude Hero + Tone + I/O)
    juce::Slider magnitudeSlider;
    juce::Slider toneHpfSlider, toneLpfSlider, widthSlider;
    juce::Slider inputSlider, mixSlider, outputSlider;
    juce::ToggleButton autoGainBtn { "AUTO GAIN" };

    // APVTS Attachments
    std::unique_ptr<ButtonAttachment> powerAtt, autoGainAtt;
    std::unique_ptr<ButtonAttachment> noiseOnAtt, wobbleOnAtt, satOnAtt, digitalOnAtt, magOnAtt, spaceOnAtt;
    std::unique_ptr<ComboBoxAttachment> noiseTypeAtt, satModelAtt;

    std::unique_ptr<SliderAttachment> noiseLevelAtt, noiseFollowAtt, noiseToneAtt;
    std::unique_ptr<SliderAttachment> wowDepthAtt, wowRateAtt, flutterDepthAtt, flutterRateAtt, wobbleStereoAtt;
    std::unique_ptr<SliderAttachment> satDriveAtt, satBiasAtt, satFocusAtt;
    std::unique_ptr<SliderAttachment> bitDepthAtt, srReduceAtt, crushSmoothAtt;
    std::unique_ptr<SliderAttachment> wearAtt, dropoutsAtt, stereoWearAtt;
    std::unique_ptr<SliderAttachment> spaceDecayAtt, spaceMixAtt;

    std::unique_ptr<SliderAttachment> magnitudeAtt, toneHpfAtt, toneLpfAtt, widthAtt;
    std::unique_ptr<SliderAttachment> inputAtt, mixAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NTapeAudioProcessorEditor)
};

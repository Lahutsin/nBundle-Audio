#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class SpectralRestorationOled : public juce::Component,
                                public juce::SettableTooltipClient
{
public:
    explicit SpectralRestorationOled(NCleanAudioProcessor& proc);

    void updateData(const NClean::MeterSnapshot& snap,
                    float rumbleHz,
                    int deHumMode,
                    float deHumAmt,
                    int deHumHarm,
                    int denoiseMode,
                    float denoiseRedDb,
                    float dereverbAmt,
                    int listenMode,
                    bool powerOn);

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> getPlotRect() const noexcept;
    int hitTestThreshNode(juce::Point<float> pos, juce::Rectangle<float> plot) const noexcept;
    float nodeOffsetToY(float offsetDb, juce::Rectangle<float> plot) const noexcept;
    float yToNodeOffset(float y, juce::Rectangle<float> plot) const noexcept;
    float freqToX(float hz, juce::Rectangle<float> plot) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> plot) const noexcept;
    float dbToY(float db, juce::Rectangle<float> plot) const noexcept;

    NCleanAudioProcessor& processor;
    NClean::MeterSnapshot latest {};
    float curRumbleHz { 0.0f };
    int curDeHumMode { 0 };
    float curDeHumAmt { 0.0f };
    int curDeHumHarm { 5 };
    int curDenoiseMode { 0 };
    float curDenoiseRed { 0.0f };
    float curDereverbAmt { 0.0f };
    int curListenMode { 0 };
    bool curPowerOn { true };

    bool hovering { false };
    juce::Point<float> hoverPt {};
    float pulsePhase { 0.0f };
    int draggedNode { -1 };
    int hoveredNode { -1 };
};

class NCleanAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit NCleanAudioProcessorEditor(NCleanAudioProcessor&);
    ~NCleanAudioProcessorEditor() override;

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

    NCleanAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NClean::MeterSnapshot currentMeters {};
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
    std::array<juce::TextButton, NClean::params::kListenModeCount> listenBtns;
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck & Right Meter
    std::unique_ptr<SpectralRestorationOled> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: De-Hum & Rumble
    std::array<juce::TextButton, NClean::params::kDeHumModeCount> humModeBtns;
    juce::Slider rumbleHzSlider;
    juce::Slider deHumAmtSlider;
    juce::Slider deHumHarmSlider;

    // Card 2: De-Click / De-Clip / De-Plosive
    juce::TextButton clickTabBtn { "CLICK" };
    juce::TextButton clipPlosTabBtn { "CLIP/PLOS" };
    bool showClipPlosiveTab { false };
    void setCard2Tab(bool showClipPlos);
    juce::Slider deClickAmtSlider;
    juce::Slider deClickSensSlider;
    juce::Slider deClipAmtSlider;
    juce::Slider deClipThreshSlider;
    juce::Slider dePlosiveAmtSlider;

    // Card 3: Spectral De-Noise
    juce::ToggleButton learnNoiseBtn { "LEARN NOISE" };
    std::array<juce::TextButton, NClean::params::kDenoiseModeCount> denoiseModeBtns;
    juce::Slider denoiseRedSlider;
    juce::Slider denoiseThreshSlider;
    juce::Slider smoothnessSlider;

    // Card 4: De-Reverb & Voice Protect / Output
    juce::Slider dereverbAmtSlider;
    juce::Slider dereverbTailSlider;
    juce::Slider dereverbFocusSlider;
    juce::Slider voiceFocusSlider;
    juce::Slider mixSlider;
    juce::Slider outTrimSlider;

    // Cached card rects for paint()
    juce::Rectangle<int> cardHumRect;
    juce::Rectangle<int> cardClickRect;
    juce::Rectangle<int> cardDenoiseRect;
    juce::Rectangle<int> cardDereverbRect;

    // APVTS Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> learnNoiseAtt;

    std::unique_ptr<SliderAttachment> rumbleHzAtt;
    std::unique_ptr<SliderAttachment> deHumAmtAtt;
    std::unique_ptr<SliderAttachment> deHumHarmAtt;
    std::unique_ptr<SliderAttachment> deClickAmtAtt;
    std::unique_ptr<SliderAttachment> deClickSensAtt;
    std::unique_ptr<SliderAttachment> deClipAmtAtt;
    std::unique_ptr<SliderAttachment> deClipThreshAtt;
    std::unique_ptr<SliderAttachment> dePlosiveAmtAtt;
    std::unique_ptr<SliderAttachment> denoiseRedAtt;
    std::unique_ptr<SliderAttachment> denoiseThreshAtt;
    std::unique_ptr<SliderAttachment> smoothnessAtt;
    std::unique_ptr<SliderAttachment> dereverbAmtAtt;
    std::unique_ptr<SliderAttachment> dereverbTailAtt;
    std::unique_ptr<SliderAttachment> dereverbFocusAtt;
    std::unique_ptr<SliderAttachment> voiceFocusAtt;
    std::unique_ptr<SliderAttachment> mixAtt;
    std::unique_ptr<SliderAttachment> outTrimAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NCleanAudioProcessorEditor)
};

#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class ImageOledDisplay : public juce::Component
{
public:
    explicit ImageOledDisplay(NImageAudioProcessor& proc);

    void updateData(const NImage::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    enum class DragTarget { None, XoverLow, XoverHigh };

    juce::Rectangle<float> getXoverStripBounds() const noexcept;
    float freqToX(float hz, juce::Rectangle<float> r) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> r) const noexcept;
    DragTarget hitTestHandle(juce::Point<float> pos) const noexcept;
    void applyDragFreq(float mouseX);

    NImageAudioProcessor& processor;
    NImage::MeterSnapshot latestMeters {};
    DragTarget dragTarget { DragTarget::None };
    DragTarget hoverTarget { DragTarget::None };
};

class NImageAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer
{
public:
    explicit NImageAudioProcessorEditor(NImageAudioProcessor&);
    ~NImageAudioProcessorEditor() override;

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
    static juce::String fmtBalance(double pct);

    NImageAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NImage::MeterSnapshot currentMeters {};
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
    std::array<juce::TextButton, 6> monitorBtns;
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<ImageOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Crossover & Mono-Maker
    juce::Slider xoverLowSlider;
    juce::Slider xoverHighSlider;
    juce::ToggleButton monoMakerBtn { "MONO MAKER" };
    juce::Slider monoMakerFreqSlider;
    juce::TextButton stereoizeModeBtn { "CLASSIC" };
    juce::Slider stereoizeSlider;
    juce::Slider dynWidthSlider;

    // Card 2: 3-Band Width & Balance + Output
    juce::Slider lowWidthSlider, lowPanSlider;
    juce::ToggleButton lowSoloBtn { "SOLO" };

    juce::Slider midWidthSlider, midPanSlider;
    juce::ToggleButton midSoloBtn { "SOLO" };

    juce::Slider highWidthSlider, highPanSlider;
    juce::ToggleButton highSoloBtn { "SOLO" };

    juce::ToggleButton autoGainBtn { "AUTO GAIN" };
    juce::Slider outputSlider;
    std::array<juce::TextButton, 4> corrGuardBtns;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> monoMakerAtt;
    std::unique_ptr<ButtonAttachment> autoGainAtt;
    std::unique_ptr<ButtonAttachment> lowSoloAtt, midSoloAtt, highSoloAtt;

    std::unique_ptr<SliderAttachment> xoverLowAtt, xoverHighAtt, monoMakerFreqAtt, stereoizeAtt, dynWidthAtt;
    std::unique_ptr<SliderAttachment> lowWidthAtt, lowPanAtt;
    std::unique_ptr<SliderAttachment> midWidthAtt, midPanAtt;
    std::unique_ptr<SliderAttachment> highWidthAtt, highPanAtt;
    std::unique_ptr<SliderAttachment> outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NImageAudioProcessorEditor)
};

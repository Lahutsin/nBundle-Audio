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

class TuneOledDisplay : public juce::Component
{
public:
    explicit TuneOledDisplay(NTuneAudioProcessor& proc);

    void updateData(const NTune::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    std::function<void()> onParameterChanged;

private:
    juce::Rectangle<float> getPlotRect() const noexcept;
    void getMidiRange(float& minMidi, float& maxMidi) const noexcept;
    int yToMidiNote(float y) const noexcept;
    void toggleNoteInScale(int pitchClass);

    NTuneAudioProcessor& processor;
    NTune::MeterSnapshot latestMeters {};
    std::array<float, NTune::Processor::kHistorySize> pitchHistory {};
    std::array<float, NTune::Processor::kHistorySize> targetHistory {};

    int hoveredMidi { -1 };
    bool isDraggingGraph { false };
    juce::Point<float> dragStartPos {};
    float dragStartRetune { 25.0f };
    float dragStartHumanize { 20.0f };
    float liveDragRetune { 25.0f };
    float liveDragHumanize { 20.0f };
};

class NTuneAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit NTuneAudioProcessorEditor(NTuneAudioProcessor&);
    ~NTuneAudioProcessorEditor() override;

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

    NTuneAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NTune::MeterSnapshot currentMeters {};
    NTune::MeterSnapshot lastPaintedMeters {};
    int lastPaintedKey { -1 }, lastPaintedScale { -1 }, lastPaintedMask { -1 };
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
    juce::TextButton liveModeBtn { "STUDIO" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<TuneOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Pitch Correction
    std::array<juce::TextButton, NTune::params::kKeyCount> keyBtns;
    std::array<juce::TextButton, NTune::params::kScaleCount> scaleBtns;
    std::array<juce::TextButton, NTune::params::kVoiceRangeCount> voiceRangeBtns;
    juce::TextButton detectKeyBtn { "DETECT KEY" };
    juce::TextButton midiTargetBtn { "MIDI TGT" };
    juce::TextButton unvoicedBypassBtn { "CONS BYPASS" };
    juce::Slider retuneSpeedSlider;
    juce::Slider amountSlider;
    juce::Slider toleranceSlider;
    juce::Slider noteTransitionSlider;
    juce::Slider humanizeSlider;
    juce::Slider vibratoSlider;
    juce::String detectKeyFeedback;
    int detectKeyFeedbackTicks { 0 };

    // Card 2: Formant & Tone
    juce::Slider formantSlider;
    juce::Slider detuneSlider;
    juce::Slider refPitchSlider;
    juce::Slider mixSlider;
    juce::Slider outputSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt, liveModeAtt, midiTargetAtt, unvoicedBypassAtt;
    std::unique_ptr<SliderAttachment> retuneSpeedAtt, amountAtt, toleranceAtt, noteTransitionAtt, humanizeAtt, vibratoAtt;
    std::unique_ptr<SliderAttachment> formantAtt, detuneAtt, refPitchAtt, mixAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NTuneAudioProcessorEditor)
};

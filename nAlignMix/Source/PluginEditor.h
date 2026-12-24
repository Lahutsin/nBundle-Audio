#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class AlignMixOledDisplay : public juce::Component
{
public:
    enum class ViewMode { GroupMatrix = 0, CorrAndWave = 1 };

    explicit AlignMixOledDisplay(NAlignMixAudioProcessor& proc);

    void updateData(const NAlignMix::GroupStatusSnapshot& groupSnap,
                    const NAlignMix::TrackSolution& sol,
                    const NAlignMix::MeterSnapshot& meters);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> getTabRect(int idx) const;
    juce::Rectangle<float> getMatrixRefBtnRect(int rowIdx) const;

    NAlignMixAudioProcessor& processor;
    NAlignMix::GroupStatusSnapshot latestGroup {};
    NAlignMix::TrackSolution latestSol {};
    NAlignMix::MeterSnapshot latestMeters {};
    ViewMode viewMode { ViewMode::GroupMatrix };
};

class NAlignMixAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer,
                                      private juce::TextEditor::Listener
{
public:
    explicit NAlignMixAudioProcessorEditor(NAlignMixAudioProcessor&);
    ~NAlignMixAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void textEditorReturnKeyPressed(juce::TextEditor&) override;
    void textEditorFocusLost(juce::TextEditor&) override;
    void commitTrackName();

    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void updatePresetDisplay();
    void refreshControlStates();
    static juce::File getUserPresetDir();

    NAlignMixAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NAlignMix::MeterSnapshot currentMeters {};
    NAlignMix::GroupStatusSnapshot currentGroup {};
    NAlignMix::TrackSolution currentSol {};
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
    juce::TextButton alignGroupBtn { "ALIGN GROUP" };
    juce::TextButton setRefBtn { "SET REF" };
    juce::TextButton resetGrpBtn { "RESET" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<AlignMixOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Group Routing & Auto Solver
    std::array<juce::TextButton, NAlignMix::params::kGroupCount> groupBtns;
    juce::TextEditor trackNameEditor;
    juce::ToggleButton pdcModeBtn { "PDC +/-25ms" };
    std::array<juce::TextButton, NAlignMix::params::kAlignModeCount> alignModeBtns;
    juce::Slider focusHpfSlider;
    juce::Slider focusLpfSlider;
    juce::Slider spectralAmtSlider;

    // Card 2: Track Alignment & Fine Trim
    juce::ToggleButton invertBtn { "INVERT 180" };
    juce::Slider delayMsSlider;
    juce::Slider fineSamplesSlider;
    juce::Slider phaseDegSlider;
    juce::Slider phaseFreqSlider;
    juce::Slider mixSlider;
    juce::Slider trimDbSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> pdcModeAtt;
    std::unique_ptr<ButtonAttachment> invertAtt;
    std::unique_ptr<SliderAttachment> focusHpfAtt;
    std::unique_ptr<SliderAttachment> focusLpfAtt;
    std::unique_ptr<SliderAttachment> spectralAmtAtt;
    std::unique_ptr<SliderAttachment> delayMsAtt;
    std::unique_ptr<SliderAttachment> fineSamplesAtt;
    std::unique_ptr<SliderAttachment> phaseDegAtt;
    std::unique_ptr<SliderAttachment> phaseFreqAtt;
    std::unique_ptr<SliderAttachment> mixAtt;
    std::unique_ptr<SliderAttachment> trimDbAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NAlignMixAudioProcessorEditor)
};

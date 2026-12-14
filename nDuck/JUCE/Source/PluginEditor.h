#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "CurveEditor.h"
#include "Panels.h"
#include "PluginProcessor.h"
#include "ScopeView.h"
#include "Widgets.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class NDuckAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer,
                                  private juce::ChangeListener
{
public:
    explicit NDuckAudioProcessorEditor(NDuckAudioProcessor&);
    ~NDuckAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

    /** Runs one UI refresh (the timer body); used by the snapshot tool. */
    void tick() { timerCallback(); }

private:
    void timerCallback() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    void addButton(juce::TextButton& button, bool toggle = false);
    void refreshPresetDisplay();
    void savePreset();
    void applyUiScale(int newScaleIndex, bool persist = true);
    void updateHistoryButtons();
    void setScopeWindow(int index);
    void updateCenterView();
    bool isScopeView() const { return scopeButton.getToggleState(); }
    juce::var getUiProperty(const char* name, const juce::var& fallback) const;
    void setUiProperty(const char* name, const juce::var& value);
    void nudgePhase(int degrees);
    void showMatchMessage(const juce::String& text);

    NDuckAudioProcessor& duckProcessor;
    NDuckLookAndFeel lnf;
    juce::TooltipWindow tooltipWindow { this, 700 };

    // Toolbar
    PowerButton powerButton;
    juce::TextButton presetPrevButton { "<" }, presetNextButton { ">" };
    nbundle::PresetDisplay presetDisplay;
    juce::TextButton saveButton { "SAVE" };
    juce::TextButton abAButton { "A" }, abCopyButton { ">" }, abBButton { "B" };
    juce::TextButton scaleButton { "100%" };
    int scaleIndex { 1 };
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment;

    // Left column
    Knob depthKnob, smoothKnob, fadeKnob, mixKnob, offsetKnob, gainKnob;

    // Center
    CurveEditor curveEditor;
    ScopeView scopeView;
    ChoiceButtons modeButtons;
    juce::TextButton undoButton { "UNDO" }, redoButton { "REDO" }, invertButton { "INV" }, flipButton { "FLIP" };
    juce::TextButton snapButton { "SNAP" };
    juce::TextButton scopeButton { "SCOPE" };
    juce::TextButton scopeScButton { "SC" }, scopePostButton { "POST" }, scopeShapeButton { "SHAPE" };
    std::array<juce::TextButton, 4> scopeWindowButtons;
    juce::TextButton freezeButton { "FREEZE" };

    // Phase strip under the curve: manual rotation + automatic match.
    ParamToggle phaseToggle;
    LabeledSlider phaseSlider, matchFreqSlider;
    juce::TextButton phaseMinusButton { "-1" }, phasePlusButton { "+1" }, phaseMatchButton { "MATCH" };
    juce::String matchMessage;
    double matchMessageTime { 0.0 };
    NDuck::DuckAnalysis::PhaseStats phaseStats;

    juce::ComboBox rateBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> rateAttachment;
    CurveBackground curveBackground;

    // Bottom: phase panel (no tabs)
    PhasePanel phasePanel;

    std::unique_ptr<juce::FileChooser> fileChooser;
    std::vector<juce::File> userPresetFiles;
    bool syncingPresetBox { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NDuckAudioProcessorEditor)
};

#pragma once

#include "PluginProcessor.h"
#include "Widgets.h"

/** Bottom panel: clash status, correlation meter, channel target, delta audition,
    2-band split ducking, Bass Mono, and contextual AUDIO trigger controls. */
class PhasePanel : public juce::Component
{
public:
    explicit PhasePanel(NDuckAudioProcessor&);
    void refresh();
    void setMessage(const juce::String& text) { message = text; repaint(messageArea); }
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void updateContextualVisibility();

    NDuckAudioProcessor& processor;

    // Row 0: Channel target + Delta + Bass Mono
    ChoiceButtons channelButtons;
    ParamToggle deltaButton;
    ParamToggle monoButton;
    LabeledSlider monoFreqSlider;

    // Row 1: 2-Band Split Ducking
    ChoiceButtons splitButtons;
    LabeledSlider splitFreqSlider;
    LabeledSlider highDepthSlider;

    // Row 2-3: Contextual AUDIO trigger controls
    LabeledSlider thresholdSlider;
    LabeledSlider holdSlider;
    LabeledSlider lookaheadSlider;
    juce::ComboBox scFilterBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> scFilterAttachment;
    LabeledSlider scFreqSlider;
    LabeledSlider scQSlider;
    ParamToggle scListenButton;

    int lastTriggerMode { -1 };
    bool lastSplitOn { false };
    int lastScFilter { -1 };

    juce::String message { "MATCH (under the curve) lines the bass up with the kick; ROTATE fine-tunes it by hand" };
    NDuck::DuckAnalysis::PhaseStats stats;
    juce::Rectangle<int> clashArea, corrArea, footerLeftArea, messageArea, footnoteArea;
};

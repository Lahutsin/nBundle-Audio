#pragma once

#include "PluginProcessor.h"
#include "Widgets.h"

/** Bottom panel: clash status, correlation meter, track vs kick level, Phase Match messages
    and Bass Mono. Rotation and MATCH live in the strip under the curve. */
class PhasePanel : public juce::Component
{
public:
    explicit PhasePanel(NDuckAudioProcessor&);
    void refresh();
    void setMessage(const juce::String& text) { message = text; repaint(messageArea); }
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    NDuckAudioProcessor& processor;
    ParamToggle monoButton;
    LabeledSlider monoFreqSlider;
    juce::String message { "MATCH (under the curve) lines the bass up with the kick; ROTATE fine-tunes it by hand" };
    NDuck::DuckAnalysis::PhaseStats stats;
    juce::Rectangle<int> clashArea, corrArea, messageArea;
};

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <memory>
#include "NBundleLookAndFeel.h"
#include "NBundlePresetBrowser.h"
#include "NBundlePresetDisplay.h"
#include "NBundleTheme.h"
#include "PluginProcessor.h"

class SpectrumOledDisplay : public juce::Component
{
public:
    explicit SpectrumOledDisplay(NMeterAudioProcessor& proc);
    void updateData(const NMeter::VisualSnapshot& vis, const NMeter::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    float getTargetCenterDb(float freqHz, int targetIdx, float slopeDbPerOct) const noexcept;
    NMeterAudioProcessor& processor;
    NMeter::VisualSnapshot visual;
    NMeter::MeterSnapshot latestMeters;
};

class GoniometerOledDisplay : public juce::Component
{
public:
    explicit GoniometerOledDisplay(NMeterAudioProcessor& proc);
    void updateData(const NMeter::VisualSnapshot& vis, const NMeter::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

private:
    NMeterAudioProcessor& processor;
    NMeter::VisualSnapshot visual;
    NMeter::MeterSnapshot latestMeters;
};

class NMeterAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit NMeterAudioProcessorEditor(NMeterAudioProcessor&);
    ~NMeterAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow();

private:
    void timerCallback() override;
    void applyScale(float newScale);
    void syncPresetUi();
    void syncDynamicControls();
    void promptLoadReferenceFile();
    void promptSaveUserPreset();
    juce::File getUserPresetsDir() const;

    NMeterAudioProcessor& processor;
    nbundle::LookAndFeel lnf;

    // Header controls
    juce::ToggleButton powerBtn;
    juce::TextButton prevPresetBtn { "<" };
    nbundle::PresetDisplay presetDisplay;
    juce::TextButton nextPresetBtn { ">" };
    juce::TextButton savePresetBtn { "SAVE" };
    juce::TextButton slotABtn { "A" };
    juce::TextButton copyAbBtn { ">" };
    juce::TextButton slotBBtn { "B" };
    juce::TextButton resetBtn { "RESET" };
    juce::TextButton scaleBtn { "100%" };

    // Upper deck displays
    SpectrumOledDisplay spectrumDisplay;
    GoniometerOledDisplay goniometerDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Loudness & Dynamics
    juce::Slider targetLufsKnob;

    // Card 2: Reference Player
    juce::TextButton loadRefBtn { "LOAD REF" };
    juce::ToggleButton refAbBtn { "REF A/B" };
    juce::ToggleButton refPlayBtn { "PLAY" };
    juce::ToggleButton refLoopBtn { "LOOP" };
    juce::ToggleButton refMatchBtn { "MATCH" };
    juce::ToggleButton showRefSpecBtn { "SPEC" };
    juce::Slider refGainKnob;

    // Card 3: Monitor Check
    std::array<juce::TextButton, NMeter::params::kAuditionBandCount> auditionBtns;
    std::array<juce::TextButton, NMeter::params::kTonalTargetCount> tonalBtns;
    juce::TextButton slopeBtn { "4.5 dB/oct" };
    juce::TextButton speedBtn { "MED" };
    juce::ToggleButton peakHoldBtn { "HOLD" };

    // Attachments
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> targetLufsAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> refAbAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> refPlayAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> refLoopAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> refMatchAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> showRefSpecAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> refGainAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> peakHoldAtt;

    // Cached card rects for paint()
    juce::Rectangle<int> cardLoudness;
    juce::Rectangle<int> cardRefPlayer;
    juce::Rectangle<int> cardMonitor;
    juce::Rectangle<int> refTrackBarRect;
    juce::Rectangle<int> refStatusBoxRect;

    NMeter::MeterSnapshot latestMeters;
    NMeter::VisualSnapshot latestVisual;

    float uiScale { 1.0f };
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NMeterAudioProcessorEditor)
};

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
    void paintSpectrumMode(juce::Graphics& g, const juce::Rectangle<float>& bounds);
    void paintHistoryMode(juce::Graphics& g, const juce::Rectangle<float>& bounds);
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
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void refreshVisualsNow();

private:
    void timerCallback() override;
    void applyUiScale(int newScaleIndex, bool persist = true);
    void syncPresetUi();
    void syncDynamicControls();
    void promptLoadReferenceFile();
    void promptSaveUserPreset();
    void seekRefBarFromX(int mouseX);
    juce::File getUserPresetsDir() const;

    NMeterAudioProcessor& processor;
    nbundle::LookAndFeel lnf;
    juce::TooltipWindow tooltipWindow { this, 500 };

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
    std::array<juce::TextButton, 5> deliveryPresetBtns;
    juce::Slider targetLufsKnob;
    juce::TextButton tpCeilingBtn { "TP -1.0" };

    // Card 2: Reference Player
    juce::TextButton loadRefBtn { "LOAD REF" };
    juce::ToggleButton refAbBtn { "REF A/B" };
    juce::ToggleButton refPlayBtn { "PLAY" };
    juce::ToggleButton refLoopBtn { "LOOP" };
    juce::ToggleButton refSyncBtn { "SYNC" };
    juce::ToggleButton refMatchBtn { "MATCH" };
    juce::ToggleButton showRefSpecBtn { "SPEC" };
    juce::TextButton refSetABtn { "SET A" };
    juce::TextButton refSetBBtn { "SET B" };
    juce::TextButton refClrLoopBtn { "CLR" };
    juce::Slider refGainKnob;

    // Card 3: Monitor Check
    std::array<juce::TextButton, NMeter::params::kAuditionBandCount> auditionBtns;
    std::array<juce::TextButton, NMeter::params::kTonalTargetCount> tonalBtns;
    juce::TextButton slopeBtn { "4.5 dB" };
    juce::TextButton speedBtn { "MED" };
    juce::ToggleButton peakHoldBtn { "HOLD" };
    juce::ToggleButton msSpecBtn { "M/S" };
    juce::TextButton historyBtn { "HIST" };

    // Attachments
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> targetLufsAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> refAbAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> refPlayAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> refLoopAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> refSyncAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> refMatchAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> showRefSpecAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> refGainAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> peakHoldAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> msSpecAtt;

    // Cached card rects for paint() and mouse interaction
    juce::Rectangle<int> cardLoudness;
    juce::Rectangle<int> cardRefPlayer;
    juce::Rectangle<int> cardMonitor;
    juce::Rectangle<int> refTrackBarRect;
    juce::Rectangle<int> refStatusBoxRect;
    bool scrubbingRefBar { false };

    NMeter::MeterSnapshot latestMeters;
    NMeter::VisualSnapshot latestVisual;

    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NMeterAudioProcessorEditor)
};

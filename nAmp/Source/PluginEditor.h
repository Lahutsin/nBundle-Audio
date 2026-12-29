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

class NAmpOledDisplay : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        public juce::SettableTooltipClient
{
public:
    explicit NAmpOledDisplay(NAmpAudioProcessor& proc);

    void updateData(const NAmp::MeterSnapshot& meters);
    void setShowTuner(bool show) { showTuner = show; repaint(); }
    bool isShowingTuner() const noexcept { return showTuner; }
    void paint(juce::Graphics& g) override;

    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

    // FileDragAndDropTarget for custom Cab WAV IR drag & drop
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    std::function<void()> onIrDropped;

private:
    juce::Rectangle<float> getPlotBox() const noexcept;
    juce::Rectangle<float> getSagMeterBox() const noexcept;
    float freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept;
    float xToFreq(float x, juce::Rectangle<float> plot) const noexcept;
    float dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept;
    int hitTestFilterHandle(juce::Point<float> pos) const noexcept;
    static bool isSupportedAudioFile(const juce::String& path);

    static constexpr float kMinDb = -36.0f;
    static constexpr float kMaxDb = 18.0f;

    NAmpAudioProcessor& processor;
    NAmp::MeterSnapshot latestMeters {};
    std::array<float, NAmp::Processor::kCurvePoints> toneCurveDb {};
    std::array<float, NAmp::Processor::kCurvePoints> totalCurveDb {};
    std::array<float, NAmp::Processor::kCurvePoints> liveSpecDb {};

    int activeHandle { 0 }; // 0=none, 1=CAB HPF, 2=CAB LPF
    int hoverHandle  { 0 };
    juce::RangedAudioParameter* activeParam { nullptr };
    bool isFileDragOver { false };
    bool showTuner { false };
    NAmp::TunerReading latestTuner {};
};

class NAmpAudioProcessorEditor : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit NAmpAudioProcessorEditor(NAmpAudioProcessor&);
    ~NAmpAudioProcessorEditor() override;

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
    void loadCustomIrDialog(bool slotB);
    void loadNamDialog();
    void setPedalboardMode(bool showPedals);
    void updatePresetDisplay();
    void refreshControlStates();
    static juce::File getUserPresetDir();

    NAmpAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NAmp::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;
    uint64_t lastReadoutHash { 0 };

    // Header Bar (46 px)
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
    juce::TextButton namBtn { "NAM" };
    juce::TextButton tunerBtn { "TUNER" };
    juce::TextButton pedalsBtn { "PEDALS" };
    juce::TextButton osBtn { "4x HQ" };
    juce::ToggleButton cabOnBtn { "CAB ON" };
    juce::TextButton scaleBtn { "100%" };
    bool showPedalboard { false };

    // Upper Deck + Right MeterBridge
    std::unique_ptr<NAmpOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: PRE-FX (GATE + OVERDRIVE)
    juce::ToggleButton odOnBtn { "OD ON" };
    juce::Slider inputSlider;
    juce::Slider gateThreshSlider;
    juce::Slider odDriveSlider;
    juce::Slider odToneSlider;
    juce::Slider odLevelSlider;

    // Card 2: AMP HEAD
    std::array<juce::TextButton, NAmp::params::kAmpModelCount> ampModelBtns;
    juce::ToggleButton brightBtn { "BRIGHT" };
    juce::Slider gainSlider;
    juce::Slider bassSlider;
    juce::Slider midSlider;
    juce::Slider trebleSlider;
    juce::Slider presenceSlider;
    juce::Slider depthSlider;
    juce::Slider masterSlider;

    // Card 3: DUAL CABINET IR MIXER
    juce::ComboBox cabABox;
    juce::TextButton loadCabABtn { "LOAD A" };
    juce::ComboBox cabBBox;
    juce::TextButton loadCabBBtn { "LOAD B" };
    juce::ToggleButton cabBPhaseBtn { "INV B" };
    juce::Slider cabBlendSlider;
    juce::Slider cabAHpfSlider;
    juce::Slider cabALpfSlider;
    juce::Slider cabBHpfSlider;
    juce::Slider cabBLpfSlider;
    juce::Slider cabAirSlider;
    juce::Slider roomMixSlider;
    juce::Slider outputSlider;

    // Pedalboard View Controls (Pre-Comp, Stereo Chorus, Tape Ping-Pong Delay)
    juce::ToggleButton compOnBtn { "COMP ON" };
    juce::Slider compAmtSlider;
    juce::ToggleButton chorusOnBtn { "CHORUS ON" };
    juce::Slider chorusMixSlider;
    juce::ToggleButton delayOnBtn { "DELAY ON" };
    juce::Slider delayMsSlider;
    juce::Slider delayFbSlider;
    juce::Slider delayMixSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt, cabOnAtt, odOnAtt, brightAtt, cabBPhaseAtt;
    std::unique_ptr<ButtonAttachment> compOnAtt, chorusOnAtt, delayOnAtt;
    std::unique_ptr<SliderAttachment> inputAtt, gateThreshAtt, odDriveAtt, odToneAtt, odLevelAtt;
    std::unique_ptr<SliderAttachment> compAmtAtt, chorusMixAtt, delayMsAtt, delayFbAtt, delayMixAtt;
    std::unique_ptr<SliderAttachment> gainAtt, bassAtt, midAtt, trebleAtt, presenceAtt, depthAtt, masterAtt;
    std::unique_ptr<SliderAttachment> cabBlendAtt, cabAHpfAtt, cabALpfAtt, cabBHpfAtt, cabBLpfAtt, cabAirAtt, roomMixAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NAmpAudioProcessorEditor)
};

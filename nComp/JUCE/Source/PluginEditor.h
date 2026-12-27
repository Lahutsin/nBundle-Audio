#pragma once

#include <array>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleLookAndFeel.h"
#include "NBundleTubePanel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class MeterNeedleComponent : public juce::Component
{
public:
    void setValue(float normalised, float fallSmoothing = 0.18f);
    void setPowerState(bool isOn);
    void setMeterMode(int modeIdx); // 0=GR, 1=IN, 2=OUT
    void paint(juce::Graphics& g) override;

private:
    float value { 0.0f };
    bool poweredOn { true };
    int meterMode { 0 };
};

class VerticalLedMeter : public juce::Component
{
public:
    void setLevel(float normL, float normR);
    void paint(juce::Graphics& g) override;

private:
    float levelL { 0.0f };
    float levelR { 0.0f };
    float peakL { 0.0f };
    float peakR { 0.0f };
};

class OledTransferDisplay : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit OledTransferDisplay(NCompAudioProcessor& proc);
    void setDisplayMode(bool showHistory);
    bool isShowingHistory() const noexcept { return historyMode; }
    void setAccentColour(juce::Colour c) { accentColour = c; }
    void mouseDown(const juce::MouseEvent&) override;
    void paint(juce::Graphics& g) override;

private:
    void paintTransferCurve(juce::Graphics& g, juce::Rectangle<float> plotArea);
    void paintHistoryGraph(juce::Graphics& g, juce::Rectangle<float> plotArea);

    NCompAudioProcessor& processor;
    bool historyMode { false };
    juce::Colour accentColour { juce::Colour::fromRGB(234, 174, 78) };
    std::array<float, NComp::NCompProcessor::kHistorySize> grHistory {};
    std::array<float, NComp::NCompProcessor::kHistorySize> inHistory {};
    int historyWritePos { 0 };
};

class NCompLookAndFeel : public nbundle::LookAndFeel
{
public:
    NCompLookAndFeel();
    void setAccentColour(juce::Colour c) { accentColour = c; }
    juce::Colour getAccentColour() const noexcept { return accentColour; }

    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float sliderPos, float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawLinearSlider(juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    void drawComboBox(juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;

private:
    juce::Colour accentColour { juce::Colour::fromRGB(234, 174, 78) };
};

class NCompButton : public juce::Button
{
public:
    enum class Style
    {
        toggle,
        mode,
        power,
        topology
    };

    NCompButton(const juce::String& name = {}, Style style = Style::toggle, juce::String primaryText = {}, juce::String secondaryText = {});
    void setAccentColour(juce::Colour c) { customAccent = c; hasCustomAccent = true; }
    void paintButton(juce::Graphics&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

private:
    Style style;
    juce::String primaryText;
    juce::String secondaryText;
    juce::Colour customAccent { juce::Colour::fromRGB(234, 174, 78) };
    bool hasCustomAccent { false };
};

class NCompAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit NCompAudioProcessorEditor(NCompAudioProcessor&);
    ~NCompAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void timerCallback() override;
    void rebuildCachedBackground();
    void addSlider(juce::Slider& slider, const juce::String& name, const juce::String& paramId, const juce::String& suffix);
    void addCompactSlider(juce::Slider& slider, juce::Label& label, juce::Label& valueLabel, const juce::String& name, const juce::String& paramId, const juce::String& suffix);
    void setChoiceParam(const juce::String& paramId, int index);
    void setFloatParam(const juce::String& paramId, float value);
    void configureToolbarButton(juce::TextButton& button, bool toggledButton = false);
    void refreshPresetFileListAsync();
    void applyUserPresetFiles(std::vector<juce::File> files);
    void rebuildPresetMenu();
    void syncPresetManager();
    void handlePresetSelectionChange();
    void stepPreset(int direction);
    void openPresetFile();
    void savePreset(bool forceSaveAs);
    void showPresetMessage(const juce::String& title, const juce::String& message) const;
    int getCurrentPresetItemId() const;
    bool syncButtonsFromState();
    void setABButtonVisualState(bool slotAActive);
    void updateTopologyAccent(int characterIdx);
    void applyUiScale(float scale, bool persist = true);
    std::array<juce::Slider*, 16> getKnobSliders();
    std::array<const juce::Slider*, 16> getKnobSliders() const;
    juce::Slider* findSliderForCaptionPoint(juce::Point<float> point);
    void beginKnobCaptionEdit(juce::Slider& slider);
    void endKnobCaptionEdit(bool applyValue);
    void applyKnobCaptionText(juce::Slider& slider, const juce::String& text);

    class PresetScanThread : public juce::Thread
    {
    public:
        explicit PresetScanThread(NCompAudioProcessorEditor& ownerIn)
            : juce::Thread("nCompPresetScan"), owner(ownerIn) {}
        void requestScan(juce::File dir, uint64_t gen);
        void run() override;

    private:
        NCompAudioProcessorEditor& owner;
        juce::CriticalSection lock;
        juce::File targetDir;
        uint64_t targetGen { 0 };
    };

    NCompAudioProcessor& processor;
    NCompLookAndFeel lnf;
    nbundle::tube::Panel tubePanel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    juce::Image cachedBackground;

    MeterNeedleComponent meterLeft;
    MeterNeedleComponent meterRight;
    VerticalLedMeter inputLedMeter;
    VerticalLedMeter outputLedMeter;
    OledTransferDisplay oledDisplay;

    // 12 Channel knobs + 4 Master/Tone knobs = 16 knobs
    juce::Slider in1Slider, in2Slider, out1Slider, out2Slider;
    juce::Slider thresh1Slider, thresh2Slider, ratio1Slider, ratio2Slider;
    juce::Slider attack1Slider, attack2Slider, release1Slider, release2Slider;
    juce::Slider kneeSlider, rangeSlider, driveSlider, mixSlider;

    // 7 Precision horizontal utility sliders
    juce::Slider linkAmountSlider, sidechainHpfSlider, sidechainLpfSlider, sidechainTiltSlider, sidechainFocusSlider, sidechainFocusFreqSlider, lookaheadSlider;
    juce::Label linkAmountLabel, sidechainHpfLabel, sidechainLpfLabel, sidechainTiltLabel, sidechainFocusLabel, sidechainFocusFreqLabel, lookaheadLabel;
    juce::Label linkAmountVal, sidechainHpfVal, sidechainLpfVal, sidechainTiltVal, sidechainFocusVal, sidechainFocusFreqVal, lookaheadVal;

    // 7-Position Topology Strip (6 classic + flagship Transparent 20dB Dual-Stage)
    std::array<std::unique_ptr<NCompButton>, 7> topologyButtons;

    // Control buttons
    NCompButton linkButton { "Link", NCompButton::Style::toggle, "LINK" };
    NCompButton listenButton { "Sidechain Listen", NCompButton::Style::toggle, "SC AUD" };
    NCompButton scButton { "Sidechain", NCompButton::Style::toggle, "EXT SC" };
    NCompButton autoGainButton { "Auto Gain", NCompButton::Style::toggle, "AUTO" };
    NCompButton autoRelButton { "Auto Release", NCompButton::Style::toggle, "AUTO REL" };
    NCompButton mslrButton { "L/R | M/S", NCompButton::Style::mode, "L/R", "M/S" };
    NCompButton powerButton { "Power", NCompButton::Style::power, "" };

    // Top toolbar buttons
    juce::TextButton presetPrevButton { "<" };
    juce::TextButton presetNextButton { ">" };
    juce::TextButton presetSaveButton { "SAVE" };
    nbundle::PresetDisplay presetDisplay;
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    juce::TextButton abCopyButton { ">" };
    juce::TextButton abAButton { "A" };
    juce::TextButton abBButton { "B" };
    juce::TextButton undoButton { "UNDO" };
    juce::TextButton redoButton { "REDO" };
    juce::TextButton deltaButton { "DELTA" };
    juce::TextButton softClipButton { "CLIP" };
    juce::TextButton osButton { "2x" };
    juce::TextButton scaleButton { "100%" };
    juce::TextButton meterModeButton { "GR" };

    juce::ComboBox presetBox;

    juce::TextEditor knobValueEditor;
    juce::Slider* editingSlider { nullptr };
    int lastMslrModeIndex { -1 };
    int lastCharacterIndex { -1 };
    int lastMeterModeIndex { -1 };
    float currentUiScale { 1.0f };
    std::vector<juce::File> userPresetFiles;
    std::atomic<uint64_t> presetScanGeneration { 0 };
    PresetScanThread presetScanThread { *this };
    bool syncingPresetBox { false };
    std::unique_ptr<juce::FileChooser> activeFileChooser;

    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ComboAttachment>> comboAttachments;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NCompAudioProcessorEditor)
};

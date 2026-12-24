#pragma once

#include <array>
#include <memory>
#include <vector>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class PhaseOledDisplay : public juce::Component
{
public:
    enum class ViewMode { Phase = 0, GroupDelay = 1, Impulse = 2 };

    explicit PhaseOledDisplay(NPhaseAudioProcessor& proc);

    void updateData(const NPhase::PhaseTelemetry& telemetry, const NPhase::DisplayCurves& curves);
    void setViewMode(ViewMode mode) { viewMode = mode; repaint(); }
    ViewMode getViewMode() const noexcept { return viewMode; }

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> getTabRect(int idx) const;

    NPhaseAudioProcessor& processor;
    NPhase::PhaseTelemetry latestTelemetry {};
    NPhase::DisplayCurves latestCurves {};
    ViewMode viewMode { ViewMode::Phase };
};

// Interactive list of hosted AU/VST3 effect slots inside the Rack card.
class RackListComponent : public juce::Component
{
public:
    explicit RackListComponent(NPhaseAudioProcessor& proc, std::function<void()> onChangedCb);

    void refreshSlots();
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    struct RowBounds
    {
        juce::Rectangle<int> row;
        juce::Rectangle<int> bypBtn;
        juce::Rectangle<int> uiBtn;
        juce::Rectangle<int> upBtn;
        juce::Rectangle<int> dnBtn;
        juce::Rectangle<int> delBtn;
    };

    RowBounds getRowBounds(int rowIdx) const;

    NPhaseAudioProcessor& processor;
    std::function<void()> onChanged;
    std::vector<NPhase::SlotUiInfo> cachedSlots;
    int hoveredRow { -1 };
};

// Searchable Obsidian & Champagne Gold overlay for picking AU/VST3 plugins to add to the Rack.
class PluginPickerOverlay : public juce::Component,
                            private juce::ListBoxModel,
                            private juce::TextEditor::Listener
{
public:
    PluginPickerOverlay(NPhase::PluginCatalog& catalogRef,
                        std::function<void(const juce::PluginDescription&)> onAddCallback,
                        std::function<void()> onCloseCallback);

    void open();
    void close();
    void refreshList();

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    // ListBoxModel
    int getNumRows() override;
    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;

    // TextEditor::Listener
    void textEditorTextChanged(juce::TextEditor&) override;
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { close(); }
    void textEditorReturnKeyPressed(juce::TextEditor&) override;

    void addSelectedRow();

    NPhase::PluginCatalog& catalog;
    std::function<void(const juce::PluginDescription&)> onAdd;
    std::function<void()> onClose;

    juce::TextEditor searchBox;
    juce::TextButton fmtAllBtn { "ALL" };
    juce::TextButton fmtAuBtn { "AU" };
    juce::TextButton fmtVstBtn { "VST3" };
    juce::TextButton scanBtn { "SCAN PLUGINS" };
    juce::TextButton addBtn { "+ ADD SELECTED" };
    juce::TextButton closeBtn { "CLOSE" };
    juce::ListBox listBox;

    int formatFilter { 0 }; // 0=ALL, 1=AU, 2=VST3
    std::vector<juce::PluginDescription> filteredPlugins;
    juce::String statusMsg;
};

class NPhaseAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit NPhaseAudioProcessorEditor(NPhaseAudioProcessor&);
    ~NPhaseAudioProcessorEditor() override;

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

    NPhaseAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NPhase::PhaseTelemetry currentTelemetry {};
    uint64_t lastCatalogRevision { 0 };
    int cachedCatalogCount { 0 };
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
    juce::TextButton calibrateBtn { "CALIBRATE" };
    juce::ToggleButton lockBtn { "LOCK" };
    juce::ToggleButton phaseFixBtn { "PHASE FIX" };
    juce::TextButton resetBtn { "RESET" };
    juce::TextButton scaleBtn { "100%" };

    // Upper Deck
    std::unique_ptr<PhaseOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Card 1: Hosted Plugin Rack (AU / VST3)
    juce::TextButton addPluginBtn { "+ ADD PLUGIN" };
    juce::TextButton scanBtn { "SCAN" };
    juce::TextButton bypassAllBtn { "BYP ALL" };
    juce::TextButton clearRackBtn { "CLEAR" };
    juce::Viewport rackViewport;
    std::unique_ptr<RackListComponent> rackList;
    juce::String rackErrorText;
    juce::String rackStatusText;

    // Card 2: Transparent Phase Linearizer
    std::array<juce::TextButton, NPhase::params::kQualityCount> qualityBtns;
    std::array<juce::TextButton, NPhase::params::kChannelModeCount> channelModeBtns;
    std::array<juce::TextButton, NPhase::params::kMonitorModeCount> monitorBtns;
    juce::ToggleButton autoLearnBtn { "LEARN" };
    juce::ToggleButton autoPolBtn { "POL" };
    juce::ToggleButton fixPdcBtn { "FIX PDC" };

    juce::Slider amountSlider;
    juce::Slider transparencySlider;
    juce::Slider lowLimitSlider;
    juce::Slider highLimitSlider;
    juce::Slider mixSlider;
    juce::Slider trimSlider;

    // Attachments
    std::unique_ptr<ButtonAttachment> powerAtt;
    std::unique_ptr<ButtonAttachment> phaseFixAtt;
    std::unique_ptr<ButtonAttachment> lockAtt;
    std::unique_ptr<ButtonAttachment> autoLearnAtt;
    std::unique_ptr<ButtonAttachment> autoPolAtt;
    std::unique_ptr<ButtonAttachment> fixPdcAtt;
    std::unique_ptr<SliderAttachment> amountAtt;
    std::unique_ptr<SliderAttachment> transparencyAtt;
    std::unique_ptr<SliderAttachment> lowLimitAtt;
    std::unique_ptr<SliderAttachment> highLimitAtt;
    std::unique_ptr<SliderAttachment> mixAtt;
    std::unique_ptr<SliderAttachment> trimAtt;

    // Plugin Picker Overlay
    std::unique_ptr<PluginPickerOverlay> pluginPicker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NPhaseAudioProcessorEditor)
};

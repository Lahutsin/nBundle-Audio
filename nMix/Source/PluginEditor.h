#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetBrowser.h"
#include "NBundlePresetDisplay.h"
#include <array>
#include <memory>
#include <vector>

class NMixAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                       private juce::Timer
{
public:
    explicit NMixAudioProcessorEditor(NMixAudioProcessor& proc);
    ~NMixAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    // Headless QA / documentation screenshot helper
    void configurePreviewState(int targetId, int oledViewIdx, int moduleTabIdx);

private:
    enum class OledView : int { MixStage = 0, TonalBalance = 1, ConflictsPhase = 2 };
    enum class ModuleTab : int { Stage = 0, Align = 1, Eq = 2, Comp = 3, Sat = 4, Width = 5, Space = 6 };

    static constexpr int kBaseW = 1200;
    static constexpr int kBaseH = 700;
    static constexpr int kMaxDeckKnobs = 7;

    // Interactive 2.5D Mix Stage + Tonal Balance + Conflicts/Phase OLED component
    class ConsoleOledDisplay final : public juce::Component
    {
    public:
        explicit ConsoleOledDisplay(NMixAudioProcessorEditor& ownerIn);
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent& e) override;
        void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

        void setView(OledView v) { view = v; repaint(); }
        OledView getView() const noexcept { return view; }
        void setYAxisLevel(bool levelMode) { yAxisLevel = levelMode; repaint(); }
        bool isYAxisLevel() const noexcept { return yAxisLevel; }

    private:
        struct CapsuleHit
        {
            int trackId { 0 };
            juce::Rectangle<float> bounds;
            float cx { 0.0f }, cy { 0.0f }, halfW { 26.0f };
        };

        void paintMixStage(juce::Graphics& g, juce::Rectangle<float> plot);
        void paintTonalBalance(juce::Graphics& g, juce::Rectangle<float> plot);
        void paintConflictsPhase(juce::Graphics& g, juce::Rectangle<float> plot);

        juce::Rectangle<float> getPlotArea() const;
        juce::Point<float> trackToStagePoint(float pan, float depth, float gainDb, juce::Rectangle<float> plot) const;

        NMixAudioProcessorEditor& owner;
        OledView view { OledView::MixStage };
        bool yAxisLevel { false };

        std::vector<CapsuleHit> lastCapsules;
        int dragTrackId { 0 };
        bool draggingWidth { false };
        float dragEdgeSign { 1.0f };
        float dragStartWidth { 100.0f };
        float dragStartX { 0.0f };
        juce::Point<float> dragOffset;
    };

    // Scrollable Left-Side Track Roster Strip
    class TrackRosterView final : public juce::Component
    {
    public:
        explicit TrackRosterView(NMixAudioProcessorEditor& ownerIn) : owner(ownerIn)
        {
            addChildComponent(scroll);
            scroll.setSingleStepSize(1.0);
        }
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override;
        void updateRange(int trackCount, int selectedRow = -1);
    private:
        static constexpr int rowH = 29, top = rowH + 4;
        int visibleRows() const { return std::max(1, (getHeight() - top) / rowH); }
        int rowWidth() const { return getWidth() - (scroll.isVisible() ? 12 : 0); }
        int firstRow() const { return juce::roundToInt(scroll.getCurrentRangeStart()); }
        juce::ScrollBar scroll { true };
        NMixAudioProcessorEditor& owner;
    };

    void timerCallback() override;
    void refreshPresetDisplay();
    void setupPresetBrowser();
    void savePresetDialog();
    void loadReferenceDialog();
    void applyUiScale(int scaleIdx);

    void selectTrackOrMaster(int trackId); // 0 = Master Bus, >0 = Track ID
    void selectModuleTab(ModuleTab tab);
    void syncDeckFromSelectedTarget();
    void applyDeckKnobChange(int knobIdx);
    void applyDeckChoiceChange(int choiceIdx);
    void toggleActiveModulePower();

    bool getSelectedTrackState(NMix::TrackControlState& out) const;
    void commitSelectedTrackState(const NMix::TrackControlState& st);
    bool isEditingOwnTrack() const noexcept;
    bool isMasterInstance() const noexcept;
    void updateRoleVisibility();
    static juce::Colour colourForRole(NMix::TrackRole r) noexcept;

    NMixAudioProcessor& processor;
    nbundle::LookAndFeel lnf;
    juce::TooltipWindow tooltipWindow { this, 500 };

    // Top console bar
    juce::ToggleButton powerBtn;
    juce::TextButton roleTrackBtn { "TRACK" }, roleMasterBtn { "MASTER" };
    juce::TextButton prevPresetBtn { "<" }, nextPresetBtn { ">" }, savePresetBtn { "SAVE" };
    nbundle::PresetDisplay presetDisplay;
    juce::TextButton undoBtn { "UNDO" }, redoBtn { "REDO" };
    juce::ComboBox genreBox;
    juce::TextButton loadRefBtn { "REF WAV" };
    juce::TextButton autoMixBtn { "AUTO MIX" };
    juce::TextButton globalRawBtn { "RAW A/B" };
    juce::TextButton phaseLinBtn { "PHASE LIN" };
    juce::TextButton scaleBtn { "100%" };

    // OLED View switchers & stage actions (positioned inside top of OLED)
    juce::TextButton viewStageBtn { "MIX STAGE" };
    juce::TextButton viewTonalBtn { "TONAL BALANCE" };
    juce::TextButton viewPhaseBtn { "CONFLICTS & PHASE" };
    juce::TextButton yAxisBtn { "Y: DEPTH" };
    juce::TextButton applyStageBtn { "GENRE STAGE" };
    juce::TextButton autoAlignBtn { "AUTO ALIGN" };
    juce::TextButton resetScanBtn { "RESET SCAN" };
    juce::TextButton clearRefBtn { "CLR REF" };

    ConsoleOledDisplay oled;
    TrackRosterView roster;
    nbundle::MeterBridge meterBridge;

    // Bottom Modular Rack Controls (dynamically bound to Selected Track OR Master Bus!)
    std::array<juce::TextButton, 7> moduleTabs;
    juce::ToggleButton modulePowerBtn { "MODULE ON" };
    juce::ComboBox targetRoleBox;
    juce::ComboBox deckChoiceBox;
    juce::ToggleButton deckToggleBtn { "INVERT 180" };
    std::array<juce::Slider, kMaxDeckKnobs> deckKnobs;
    std::array<juce::String, kMaxDeckKnobs> deckLabels;
    std::array<juce::String, kMaxDeckKnobs> deckValues;
    int activeKnobCount { 6 };

    // Selection state
    int selectedTargetId { 0 }; // 0 = Master Bus, >0 = Track ID
    ModuleTab activeTab { ModuleTab::Eq };
    bool syncingDeck { false };
    uint64_t displayedRevision {};

    // Scale & browser
    static constexpr std::array<float, 6> kScales { 0.75f, 0.90f, 1.0f, 1.15f, 1.25f, 1.50f };
    int scaleIndex { 2 };

    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Cached layout areas for clean partial repaints
    juce::Rectangle<int> deckCardArea;
    juce::Rectangle<int> rosterCardArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NMixAudioProcessorEditor)
};

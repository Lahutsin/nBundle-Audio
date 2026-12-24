#pragma once

#include <array>
#include <memory>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"

class DelayOledDisplay : public juce::Component
{
public:
    explicit DelayOledDisplay(NDelayAudioProcessor& proc);

    void updateData(const NDelay::MeterSnapshot& meters);
    void paint(juce::Graphics& g) override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> getMainPlotRect() const noexcept;

    NDelayAudioProcessor& processor;
    NDelay::MeterSnapshot snap {};
    std::array<float, NDelay::Processor::kWaveformBins> loopWaveform {};
    float animPhase    { 0.0f };
    float smoothDuckGr { 0.0f };
    float smoothWetL   { 0.0f };
    float smoothWetR   { 0.0f };
    int   dragHandle   { 0 }; // 0=none, 1=trimStart, 2=trimEnd
    juce::RangedAudioParameter* activeTrimParam { nullptr };

    // Cached OLED feedback filter biquads (avoid per-frame redesign)
    mutable nbundle::dsp::Biquad64 cachedHpBq, cachedLpBq, cachedModeBq, cachedMultBq;
    mutable float cachedHpfHz { -1.0f };
    mutable float cachedLpfHz { -1.0f };
    mutable float cachedFilterQ { -1.0f };
    mutable int   cachedMode { -1 };
    mutable int   cachedMultIdx { -1 };
    void ensureFilterCurveCurrent() const noexcept;
};

class NDelayAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit NDelayAudioProcessorEditor(NDelayAudioProcessor&);
    ~NDelayAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void refreshVisualsNow() { timerCallback(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void applyUiScale(int newScaleIndex, bool persist = true);
    void savePresetDialog();
    void saveLoopWavDialog();
    void loadLoopWavDialog();
    void updatePresetDisplay();
    void refreshControlStates();
    void handleTapTempo();
    void updateHoverAndAudition();
    void restoreAudition();
    static juce::File getUserPresetDir();
    static juce::File getUserLoopDir();

    NDelayAudioProcessor& processor;
    nbundle::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 500 };
    int scaleIndex { 1 }; // 0=75%, 1=100%, 2=125%, 3=150%
    NDelay::MeterSnapshot currentMeters {};
    std::unique_ptr<juce::FileChooser> fileChooser;
    uint64_t lastReadoutHash { 0 };

    // Hover Help & Hover Audition state
    juce::String helpStripText { "Hover any control for details  |  Cmd+Opt Hover: Audition Neutral" };
    juce::String auditionParamId;
    float        auditionSavedPlain { 0.0f };
    bool         auditionActive     { false };

    // Header bar
    juce::ToggleButton powerBtn;
    juce::TextButton prevPresetBtn { "<" };
    nbundle::PresetDisplay presetDisplay;
    juce::TextButton nextPresetBtn { ">" };
    juce::TextButton savePresetBtn { "SAVE" };
    juce::TextButton slotABtn { "A" };
    juce::TextButton copyABBtn { ">" };
    juce::TextButton slotBBtn { "B" };
    juce::TextButton undoBtn { "UNDO" };
    juce::TextButton redoBtn { "REDO" };
    juce::ToggleButton freezeBtn { "FREEZE" };
    juce::TextButton scaleBtn { "100%" };

    // Upper display & shared MeterBridge
    std::unique_ptr<DelayOledDisplay> oledDisplay;
    nbundle::MeterBridge meterBridge;

    // Performance Strip: LOOPER & SAMPLER
    juce::ToggleButton loopMuteBtn   { "MUTE" };
    juce::ToggleButton loopRevBtn    { "REV" };
    juce::ToggleButton loopSnapBtn   { "SNAP" };
    juce::TextButton   trigPadBtn    { "TRIG PAD" };
    juce::ToggleButton trigSoloBtn   { "LAYER" };
    juce::ToggleButton trigFxBtn     { "FX" };
    juce::ToggleButton loopCutRelBtn { "CUT REL" };
    juce::ToggleButton gridLockBtn   { "GRID" };
    juce::TextButton   gridDivBtn    { "1/16" };
    juce::TextButton   loadLoopBtn   { "LOAD" };
    juce::TextButton   saveLoopBtn   { "SAVE WAV" };
    juce::ToggleButton throwModeBtn  { "THROW" };
    juce::TextButton   throwHoldBtn  { "SEND" };
    juce::ToggleButton tapeBrakeBtn  { "BRAKE" };

    juce::Slider loopPitchSlider;
    juce::Slider loopTuneSlider;
    juce::Slider trigGainSlider;
    juce::Slider loopTrimStartSlider;
    juce::Slider loopTrimEndSlider;

    // Card 1: MODE & TIME
    std::array<juce::TextButton, NDelay::params::kModeCount> modeBtns;
    juce::ToggleButton syncBtn { "SYNC" };
    juce::ToggleButton linkBtn { "LINK" };
    juce::ToggleButton pingPongBtn { "P-PONG" };
    juce::TextButton   tapBtn { "TAP" };
    juce::TextButton   multiplyBtn { "1X" };
    juce::TextButton   timeModeBtn { "REPITCH" };
    juce::TextButton   tapPatternBtn { "SINGLE" };
    juce::ToggleButton primeStepsBtn { "PRIME" };
    juce::ToggleButton liveRevBtn    { "LIVE REV" };
    juce::TextButton   sendShapeBtn  { "IN: FULL" };
    juce::Slider timeLSlider;
    juce::Slider timeRSlider;
    juce::Slider divLSlider;
    juce::Slider divRSlider;
    juce::Slider offsetSlider;
    juce::Slider delayAdjustSlider;
    juce::Slider tapWarpSlider;

    // Tap tempo history (hi-res ms timestamps)
    std::array<double, 4> tapHistoryMs {};
    int tapCount { 0 };

    // Card 2: FEEDBACK & TONE
    juce::TextButton   routingAlgoBtn { "PARALLEL" };
    juce::TextButton   pitchFbBtn { "PITCH: OFF" };
    juce::ToggleButton fbLinkBtn { "FB LNK" };
    juce::ToggleButton cleanFirstBtn { "CLEAN 1ST" };
    juce::TextButton   phaseInvBtn { "PHASE: 0" };
    juce::Slider feedbackSlider;
    juce::Slider fbRSlider;
    juce::Slider crossFbSlider;
    juce::Slider driveSlider;
    juce::Slider hpfSlider;
    juce::Slider lpfSlider;
    juce::Slider filterQSlider;
    juce::Slider diffusionSlider;

    // Card 3: MOD & DUCKING
    juce::ToggleButton extScBtn { "EXT SC" };
    juce::TextButton   extScModeBtn { "SC: DUCK" };
    juce::TextButton   modShapeBtn { "SHAPE: SINE" };
    juce::ToggleButton modSyncBtn { "VCO SYNC" };
    juce::Slider modRateSlider;
    juce::Slider modDivSlider;
    juce::Slider modDepthSlider;
    juce::Slider duckSlider;
    juce::Slider duckThrSlider;
    juce::Slider duckRelSlider;
    juce::Slider envToLpfSlider;

    // Card 4: OUTPUT & MIX
    juce::ToggleButton msModeBtn { "L/R" };
    juce::ToggleButton bypassKeepBtn { "TAIL" };
    juce::ToggleButton muteLBtn { "MUTE L" };
    juce::ToggleButton muteRBtn { "MUTE R" };
    juce::ToggleButton killDryBtn { "KILL" };
    juce::ToggleButton mixLockBtn { "LOCK" };
    juce::Slider panLSlider;
    juce::Slider panRSlider;
    juce::Slider widthSlider;
    juce::Slider outputSlider;
    juce::Slider mixSlider;

    // Overlay Preset Browser (added last)
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser;
    juce::String currentUserPresetPath;

    // APVTS attachments
    std::unique_ptr<ButtonAttachment> powerAtt, syncAtt, linkAtt, pingPongAtt, freezeAtt, primeStepsAtt, liveRevAtt;
    std::unique_ptr<ButtonAttachment> fbLinkAtt, cleanFirstAtt;
    std::unique_ptr<ButtonAttachment> extScAtt, modSyncAtt;
    std::unique_ptr<ButtonAttachment> killDryAtt, mixLockAtt, msModeAtt, bypassKeepAtt, muteLAtt, muteRAtt;
    std::unique_ptr<ButtonAttachment> loopMuteAtt, loopRevAtt, loopSnapAtt, loopCutRelAtt, trigSoloAtt, trigFxAtt, gridLockAtt;
    std::unique_ptr<ButtonAttachment> throwModeAtt, tapeBrakeAtt;

    std::unique_ptr<SliderAttachment> timeLAtt, timeRAtt, divLAtt, divRAtt, offsetAtt, delayAdjustAtt, tapWarpAtt;
    std::unique_ptr<SliderAttachment> feedbackAtt, fbRAtt, crossFbAtt, driveAtt, hpfAtt, lpfAtt, filterQAtt, diffusionAtt;
    std::unique_ptr<SliderAttachment> modRateAtt, modDivAtt, modDepthAtt, duckAtt, duckThrAtt, duckRelAtt, envToLpfAtt;
    std::unique_ptr<SliderAttachment> panLAtt, panRAtt, widthAtt, outputAtt, mixAtt;
    std::unique_ptr<SliderAttachment> loopPitchAtt, loopTuneAtt, trigGainAtt, loopTrimStartAtt, loopTrimEndAtt;

    // Cached card rects for paint()
    juce::Rectangle<int> looperCardRect;
    juce::Rectangle<int> modeTimeCardRect;
    juce::Rectangle<int> feedbackToneCardRect;
    juce::Rectangle<int> modDuckCardRect;
    juce::Rectangle<int> outputMixCardRect;
    juce::Rectangle<int> helpStripRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NDelayAudioProcessorEditor)
};

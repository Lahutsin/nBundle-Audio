#include "PluginEditor.h"

#include <cmath>
#include "FactoryPresets.h"
#include "Theme.h"
#include "NBundleLookAndFeel.h"

using namespace NDuck::theme;
namespace P = NDuck::params;

namespace
{
constexpr int kUserPresetIdBase = 1000;
constexpr double kMatchMessageSeconds = 10.0;
constexpr std::array<float, 4> kUiScales { 0.75f, 1.0f, 1.25f, 1.5f };

struct Layout
{
    static constexpr int width = 1180;
    static constexpr int height = 548;

    static inline const juce::Rectangle<int> toolbar { 5, 8, 1170, 41 };
    static inline const juce::Rectangle<int> leftPanel { 5, 60, 170, 300 };
    static inline const juce::Rectangle<int> centerPanel { 181, 60, 994, 300 };
    static inline const juce::Rectangle<int> bottomPanel { 5, 366, 1170, 174 };

    static inline const juce::Rectangle<int> view { 191, 94, 974, 228 };
    static inline const juce::Rectangle<int> phaseStrip { 191, 328, 974, 24 };
    static inline const juce::Rectangle<int> corrReadout { 414, 66, 72, 22 };
    static inline const juce::Rectangle<int> modeButtons { 492, 66, 134, 22 };
    static inline const juce::Rectangle<int> rateLabel { 634, 66, 36, 22 };
    static inline const juce::Rectangle<int> rateCombo { 672, 66, 74, 22 };
    static inline const juce::Rectangle<int> matchOverlay { 235, 102, 922, 24 };
    static inline const juce::Rectangle<int> bottomContent { 17, 378, 1146, 152 };
};


struct ScopeWindow { const char* label; const char* longLabel; double quarterNotes; };
constexpr std::array<ScopeWindow, 4> kScopeWindows { { { "1/2", "1/2 BEAT", 0.5 }, { "1 BT", "1 BEAT", 1.0 }, { "2 BT", "2 BEATS", 2.0 }, { "1 BAR", "1 BAR", 4.0 } } };
} // namespace

//==============================================================================
NDuckAudioProcessorEditor::NDuckAudioProcessorEditor(NDuckAudioProcessor& p)
    : juce::AudioProcessorEditor(&p)
    , duckProcessor(p)
    , depthKnob(p.getState(), P::depth, "Depth")
    , smoothKnob(p.getState(), P::smooth, "Smooth")
    , fadeKnob(p.getState(), P::fade, "Fade")
    , mixKnob(p.getState(), P::mix, "Mix")
    , offsetKnob(p.getState(), P::offset, "Offset")
    , gainKnob(p.getState(), P::output, "Track Gain")
    , scopeView(p.getAnalysis())
    , modeButtons(p.getState(), P::mode, { "SYNC", "MIDI", "AUDIO" }, 3)
    , phaseToggle(p.getState(), P::rotateOn, "PHASE")
    , phaseSlider(p.getState(), P::rotateAngle, "Rotate", 54, 40)
    , matchFreqSlider(p.getState(), P::matchFreq, "Below", 44, 54)
    , phasePanel(p)
{
    setLookAndFeel(&lnf);
    auto& state = duckProcessor.getState();

    // Toolbar ------------------------------------------------------------------------
    addAndMakeVisible(powerButton);
    powerButton.setTooltip("Power (bypass)");
    powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(state, P::power, powerButton);

    for (auto* b : { &presetPrevButton, &presetNextButton, &saveButton, &abCopyButton, &scaleButton })
        addButton(*b);
    for (auto* b : { &abAButton, &abBButton })
        addButton(*b, true);
    addAndMakeVisible(presetDisplay);

    presetPrevButton.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    presetNextButton.onClick = [this] { if (presetBrowser) presetBrowser->step(1); };
    presetDisplay.onClick = [this]
    {
        if (!presetBrowser) return;
        if (presetBrowser->isOpen()) presetBrowser->close();
        else presetBrowser->open();
    };
    saveButton.onClick = [this] { savePreset(); };
    abAButton.onClick = [this] { duckProcessor.selectABSlot(0); };
    abBButton.onClick = [this] { duckProcessor.selectABSlot(1); };
    abCopyButton.onClick = [this] { duckProcessor.copyActiveABSlotToInactive(); };
    abCopyButton.setTooltip("Copy the active slot to the other one");
    scaleButton.setTooltip("Cycle UI scale (75% / 100% / 125% / 150%)");
    scaleButton.onClick = [this] { applyUiScale((scaleIndex + 1) % 4); };

    // Left column --------------------------------------------------------------------
    offsetKnob.setBipolar(true);
    offsetKnob.getSlider().setTooltip("Offset: shifts the ducking curve in time (-50% to +50% of a cycle)");
    gainKnob.setBipolar(true);
    fadeKnob.getSlider().setTooltip("Fade: smooth cosine transition into each new cycle. In SYNC it ends exactly on the beat, "
                                    "so the bass fades out before the kick instead of being cut (no chewing/clicks)");
    for (auto* k : { &depthKnob, &smoothKnob, &fadeKnob, &mixKnob, &offsetKnob, &gainKnob })
        addAndMakeVisible(*k);

    // Center: curve with kick + bass behind it -----------------------------------------
    addAndMakeVisible(curveEditor);
    curveEditor.setCurve(duckProcessor.getCurve());
    curveEditor.paintBackground = [this] (juce::Graphics& g, juce::Rectangle<float> area)
    {
        curveBackground.paint(g, area);
    };
    curveEditor.onCurveChanged = [this] (const NDuck::DuckCurve& c) { duckProcessor.setCurve(c, true, false); };
    curveEditor.onGridChanged = [this] (int divisions) { setUiProperty("uiGridX", divisions); };
    curveEditor.setGridDivisions(static_cast<int>(getUiProperty("uiGridX", 4)));
    curveEditor.onHistoryChanged = [this] { updateHistoryButtons(); };

    addChildComponent(scopeView);

    for (auto* b : { &scopeButton, &snapButton, &scopeScButton, &scopePostButton, &scopeShapeButton, &freezeButton })
        addButton(*b, true);
    for (auto* b : { &undoButton, &redoButton, &invertButton, &flipButton })
        addButton(*b);

    snapButton.setTooltip("Snap dragged curve points to X/Y grid (hold Shift to temporarily override)");
    const bool initSnap = static_cast<bool>(getUiProperty("uiSnap", false));
    snapButton.setToggleState(initSnap, juce::dontSendNotification);
    curveEditor.setSnapEnabled(initSnap);
    snapButton.onClick = [this]
    {
        const bool next = !snapButton.getToggleState();
        snapButton.setToggleState(next, juce::dontSendNotification);
        curveEditor.setSnapEnabled(next);
        setUiProperty("uiSnap", next);
    };

    modeButtons.getButton(0).setTooltip("SYNC: lock ducking curve to host tempo & beat grid");
    modeButtons.getButton(1).setTooltip("MIDI: trigger one-shot ducking curve on incoming MIDI Note-On");
    modeButtons.getButton(2).setTooltip("AUDIO: trigger one-shot ducking curve from sidechain/input transient (with Lookahead PDC)");
    addAndMakeVisible(modeButtons);

    scopeButton.setTooltip("Oscilloscope: kick, bass and curve over 1/2 beat .. 1 bar");
    scopeButton.setToggleState(static_cast<bool>(getUiProperty("uiScope", false)), juce::dontSendNotification);
    scopeButton.onClick = [this]
    {
        scopeButton.setToggleState(!scopeButton.getToggleState(), juce::dontSendNotification);
        setUiProperty("uiScope", scopeButton.getToggleState());
        updateCenterView();
    };

    const std::pair<juce::TextButton*, ScopeView::Trace> traceButtons[] {
        { &scopeScButton, ScopeView::sc }, { &scopePostButton, ScopeView::post }, { &scopeShapeButton, ScopeView::shape }
    };
    for (const auto& [button, trace] : traceButtons)
    {
        button->setToggleState(scopeView.isShown(trace), juce::dontSendNotification);
        button->onClick = [this, b = button, t = trace]
        {
            b->setToggleState(!b->getToggleState(), juce::dontSendNotification);
            scopeView.setShown(t, b->getToggleState());
        };
    }
    freezeButton.onClick = [this] { freezeButton.setToggleState(!freezeButton.getToggleState(), juce::dontSendNotification); scopeView.setFrozen(freezeButton.getToggleState()); };

    for (int i = 0; i < 4; ++i)
    {
        auto& b = scopeWindowButtons[static_cast<size_t>(i)];
        b.setButtonText(kScopeWindows[static_cast<size_t>(i)].label);
        addButton(b, true);
        b.onClick = [this, i] { setScopeWindow(i); };
    }
    setScopeWindow(static_cast<int>(getUiProperty("uiScopeWindow", 1)));

    undoButton.onClick = [this] { curveEditor.undo(); };
    redoButton.onClick = [this] { curveEditor.redo(); };
    invertButton.onClick = [this] { curveEditor.invert(); };
    flipButton.onClick = [this] { curveEditor.flip(); };
    undoButton.setTooltip("Undo curve edit (Cmd/Ctrl+Z)");
    redoButton.setTooltip("Redo curve edit (Shift+Cmd/Ctrl+Z)");
    invertButton.setTooltip("Invert the curve vertically");
    flipButton.setTooltip("Mirror the curve in time");
    updateHistoryButtons();

    // Phase strip ----------------------------------------------------------------------
    phaseToggle.setTooltip("Phase rotation on/off (no latency)");
    phaseSlider.getSlider().setTooltip("Rotate the phase of the track until the bass lines up with the kick (double-click = 0)");
    matchFreqSlider.getSlider().setTooltip("MATCH compares kick and bass below this frequency");
    phaseMinusButton.setTooltip("Rotate -1 degree");
    phasePlusButton.setTooltip("Rotate +1 degree");
    phaseMatchButton.setTooltip("Listens to ~2 s of kick, then rotates the bass to line up with it (includes the Bass Mono phase shift)");
    addAndMakeVisible(phaseToggle);
    addAndMakeVisible(phaseSlider);
    addAndMakeVisible(matchFreqSlider);
    for (auto* b : { &phaseMinusButton, &phasePlusButton, &phaseMatchButton })
        addButton(*b);
    phaseMinusButton.onClick = [this] { nudgePhase(-1); };
    phasePlusButton.onClick = [this] { nudgePhase(1); };
    phaseMatchButton.onClick = [this]
    {
        duckProcessor.startPhaseMatch();
        showMatchMessage("MATCH: listening to the kick...");
        phasePanel.setMessage(matchMessage);
    };

    // Rate in the curve header --------------------------------------------------------
    rateBox.addItemList(P::rateNames(), 1);
    rateBox.setTooltip("Length of one curve cycle");
    rateAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(state, P::rate, rateBox);
    addAndMakeVisible(rateBox);

    addAndMakeVisible(phasePanel);

    // Unified Overlay Preset Browser (added last so it renders on top)
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName = "nDuck";
        adapter.filePatterns = "*.nduckpreset;*.xml";
        adapter.getUserDirectory = [this] { return duckProcessor.getUserPresetDirectory(); };
        adapter.listPresets = [this]
        {
            std::vector<nbundle::PresetEntry> entries;
            for (int i = 0; i < static_cast<int>(NDuck::kFactoryPresets.size()); ++i)
            {
                nbundle::PresetEntry e;
                e.key = "factory:" + juce::String(i);
                e.name = NDuck::kFactoryPresets[static_cast<size_t>(i)].name;
                e.category = "Sidechain";
                e.isUser = false;
                e.factoryIndex = i;
                entries.push_back(std::move(e));
            }
            userPresetFiles = duckProcessor.getUserPresetFiles();
            for (const auto& f : userPresetFiles)
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                e.name = f.getFileNameWithoutExtension();
                e.category = "User";
                e.isUser = true;
                e.file = f;
                entries.push_back(std::move(e));
            }
            return entries;
        };
        adapter.getCurrentKey = [this]() -> juce::String
        {
            if (duckProcessor.isCurrentPresetFactory())
                return "factory:" + juce::String(duckProcessor.getCurrentProgram());
            const auto f = duckProcessor.getCurrentUserPresetFile();
            if (f != juce::File())
                return "user:" + f.getFullPathName();
            return {};
        };
        adapter.loadPreset = [this](const nbundle::PresetEntry& entry, juce::String& statusOut) -> bool
        {
            if (entry.isUser)
            {
                juce::String err;
                if (duckProcessor.loadPresetFromFile(entry.file, &err))
                {
                    statusOut = "Loaded user preset: " + entry.name;
                    return true;
                }
                statusOut = err.isNotEmpty() ? err : "Failed to load preset.";
                return false;
            }
            duckProcessor.setCurrentProgram(entry.factoryIndex);
            statusOut = "Loaded: " + entry.name + " (" + entry.category + ")";
            return true;
        };
        adapter.onSaveAs = [this] { savePreset(); };
        adapter.onInit = [this] { duckProcessor.setCurrentProgram(0); };
        adapter.importPreset = [this](const juce::File& src, juce::String& statusOut) -> bool
        {
            auto dir = duckProcessor.getUserPresetDirectory();
            dir.createDirectory();
            auto dest = dir.getChildFile(src.getFileName());
            if (src != dest)
                src.copyFileTo(dest);
            juce::String err;
            if (duckProcessor.loadPresetFromFile(dest, &err))
            {
                statusOut = "Imported: " + dest.getFileNameWithoutExtension();
                return true;
            }
            statusOut = err.isNotEmpty() ? err : "Invalid nDuck preset file.";
            return false;
        };
        adapter.onPresetChanged = [this] { refreshPresetDisplay(); };

        presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
        addChildComponent(*presetBrowser);
    }

    duckProcessor.addChangeListener(this);

    setSize(Layout::width, Layout::height);
    applyUiScale(nbundle::nearestScaleIndex(nbundle::loadSavedUiScale("nDuck", 1.0f), kUiScales), false);
    updateCenterView();
    refreshPresetDisplay();
    timerCallback();
    startTimerHz(30);
}

NDuckAudioProcessorEditor::~NDuckAudioProcessorEditor()
{
    stopTimer();
    duckProcessor.removeChangeListener(this);
    setLookAndFeel(nullptr);
}

void NDuckAudioProcessorEditor::addButton(juce::TextButton& button, bool toggle)
{
    button.setClickingTogglesState(false);
    button.setToggleable(toggle);
    addAndMakeVisible(button);
}

juce::var NDuckAudioProcessorEditor::getUiProperty(const char* name, const juce::var& fallback) const
{
    return duckProcessor.getState().state.getProperty(name, fallback);
}

void NDuckAudioProcessorEditor::setUiProperty(const char* name, const juce::var& value)
{
    duckProcessor.getState().state.setProperty(name, value, nullptr);
}

void NDuckAudioProcessorEditor::nudgePhase(int degrees)
{
    const int angle = (juce::roundToInt(duckProcessor.getParam(P::rotateAngle)) + degrees + 360) % 360;
    duckProcessor.setParam(P::rotateAngle, static_cast<float>(angle));
    if (duckProcessor.getParam(P::rotateOn) < 0.5f)
        duckProcessor.setParam(P::rotateOn, 1.0f);
}

void NDuckAudioProcessorEditor::showMatchMessage(const juce::String& text)
{
    matchMessage = text;
    matchMessageTime = juce::Time::getMillisecondCounterHiRes() * 0.001;
    repaint(Layout::matchOverlay.expanded(2));
}

//==============================================================================
void NDuckAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(body);
    g.fillRect(getLocalBounds().withTrimmedTop(54));

    drawPanel(g, Layout::toolbar.toFloat(), toolbar, 5.0f);
    nbundle::theme::drawBrandBadge(g, { Layout::toolbar.getX() + 12, Layout::toolbar.getY() + 2, 86, Layout::toolbar.getHeight() - 4 },
                                   "nDuck", "SIDECHAIN");
    for (const auto& panel : { Layout::leftPanel, Layout::centerPanel, Layout::bottomPanel })
        drawPanel(g, panel.toFloat(), section);

    drawShadowedText(g, isScopeView() ? "SCOPE" : "CURVE",
                     { static_cast<float>(Layout::centerPanel.getX() + 12), static_cast<float>(Layout::centerPanel.getY() + 8), 70.0f, 16.0f },
                     juce::Justification::centredLeft, font(11.0f, juce::Font::bold), text.withAlpha(0.9f));

    if (!isScopeView())
    {
        // Legend: what is drawn behind the curve.
        const int ly = Layout::centerPanel.getY() + 17;
        g.setFont(font(10.0f, juce::Font::bold));
        g.setColour(scColour);
        g.fillRect(246, ly - 1, 10, 3);
        g.drawText("KICK (SC)", juce::Rectangle<int>(260, ly - 7, 62, 14), juce::Justification::centredLeft);
        g.setColour(postColour);
        g.fillRect(324, ly - 1, 10, 3);
        g.drawText("BASS (POST)", juce::Rectangle<int>(338, ly - 7, 74, 14), juce::Justification::centredLeft);

        const bool present = phaseStats.sidechainPresent;
        g.setFont(font(10.5f, juce::Font::bold));
        g.setColour(!present ? textDim : (phaseStats.correlation >= 0.3f ? good : (phaseStats.correlation >= -0.3f ? warn : bad)));
        g.drawText(present ? "CORR " + juce::String(phaseStats.correlation, 2) : "NO KICK", Layout::corrReadout, juce::Justification::centredLeft);

        g.setFont(font(10.5f, juce::Font::bold));
        g.setColour(text.withAlpha(0.8f));
        g.drawText("RATE", Layout::rateLabel, juce::Justification::centredLeft);
    }

}

void NDuckAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
{
    if (isScopeView() || matchMessage.isEmpty())
        return;

    const bool listening = duckProcessor.isPhaseMatchListening();
    const double age = juce::Time::getMillisecondCounterHiRes() * 0.001 - matchMessageTime;
    if (!listening && age > kMatchMessageSeconds)
        return;

    auto box = Layout::matchOverlay.toFloat();
    g.setColour(glass.withAlpha(0.88f));
    g.fillRoundedRectangle(box, 4.0f);
    drawOutline(g, box, 4.0f);

    if (listening)
    {
        const float progress = duckProcessor.getPhaseMatchProgress();
        g.setColour(accent.withAlpha(0.35f));
        g.fillRoundedRectangle(box.reduced(2.0f).withWidth((box.getWidth() - 4.0f) * progress), 3.0f);
    }

    g.setFont(font(11.5f, juce::Font::bold));
    g.setColour(listening ? accentBright : text);
    const auto shown = listening ? "MATCH: listening to the kick... " + juce::String(juce::roundToInt(duckProcessor.getPhaseMatchProgress() * 100.0f)) + " %"
                                 : matchMessage;
    g.drawFittedText(shown, box.reduced(10.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1);
}

void NDuckAudioProcessorEditor::resized()
{
    // Toolbar
    constexpr int buttonH = 26;
    const int ty = Layout::toolbar.getY() + (Layout::toolbar.getHeight() - buttonH) / 2;
    int x = Layout::toolbar.getX() + 104;
    powerButton.setBounds(x, ty, 30, buttonH);
    x += 40;
    presetPrevButton.setBounds(x, ty, 28, buttonH);
    x += 34;

    int right = Layout::toolbar.getRight() - 10;
    scaleButton.setBounds(right - 52, ty, 52, buttonH);
    right -= 62;
    for (auto* b : { &abBButton, &abCopyButton, &abAButton })
    {
        const int bw = (b == &abCopyButton) ? 24 : 28;
        b->setBounds(right - bw, ty, bw, buttonH);
        right -= bw + 4;
    }
    right -= 10;
    saveButton.setBounds(right - 52, ty, 52, buttonH);
    right -= 58;
    presetNextButton.setBounds(right - 28, ty, 28, buttonH);
    right -= 34;
    presetDisplay.setBounds(x, ty, right - x, buttonH);
    if (presetBrowser)
        presetBrowser->setBounds(0, 0, Layout::width, Layout::height);

    // Left column
    // Symmetrical 2x3 grid: Depth | Smooth, Fade | Mix, Offset | Track Gain.
    const int lx = Layout::leftPanel.getX() + 6;
    const int ly0 = Layout::leftPanel.getY() + 8;
    depthKnob.setBounds(lx, ly0, 79, 94);
    smoothKnob.setBounds(lx + 79, ly0, 79, 94);
    fadeKnob.setBounds(lx, ly0 + 96, 79, 94);
    mixKnob.setBounds(lx + 79, ly0 + 96, 79, 94);
    offsetKnob.setBounds(lx, ly0 + 192, 79, 94);
    gainKnob.setBounds(lx + 79, ly0 + 192, 79, 94);

    // Center header
    const int hy = Layout::centerPanel.getY() + 6;
    int hx = Layout::centerPanel.getRight() - 10;
    scopeButton.setBounds(hx - 60, hy, 60, 22);
    hx -= 60 + 10;
    snapButton.setBounds(hx - 48, hy, 48, 22);
    hx -= 48 + 6;
    for (auto* b : { &flipButton, &invertButton, &redoButton, &undoButton })
    {
        const int w = (b == &flipButton) ? 40 : ((b == &invertButton) ? 36 : 48);
        b->setBounds(hx - w, hy, w, 22);
        hx -= w + 4;
    }

    int sx = 260;
    for (auto* b : { &scopeScButton, &scopePostButton, &scopeShapeButton })
    {
        const int w = b == &scopeScButton ? 36 : (b == &scopeShapeButton ? 56 : 48);
        b->setBounds(sx, hy, w, 22);
        sx += w + 4;
    }
    sx += 14;
    for (auto& b : scopeWindowButtons)
    {
        b.setBounds(sx, hy, 48, 22);
        sx += 52;
    }
    freezeButton.setBounds(sx + 10, hy, 64, 22);

    curveEditor.setBounds(Layout::view);
    scopeView.setBounds(Layout::view.withHeight(Layout::view.getHeight() + Layout::phaseStrip.getHeight() + 6));

    const auto strip = Layout::phaseStrip;
    phaseToggle.setBounds(strip.getX(), strip.getY(), 60, strip.getHeight());
    phaseMinusButton.setBounds(strip.getX() + 66, strip.getY(), 30, strip.getHeight());
    phaseSlider.setBounds(strip.getX() + 102, strip.getY(), 500, strip.getHeight());
    phasePlusButton.setBounds(strip.getX() + 608, strip.getY(), 30, strip.getHeight());
    phaseMatchButton.setBounds(strip.getX() + 650, strip.getY(), 70, strip.getHeight());
    matchFreqSlider.setBounds(strip.getX() + 732, strip.getY(), strip.getWidth() - 732, strip.getHeight());

    modeButtons.setBounds(Layout::modeButtons);
    rateBox.setBounds(Layout::rateCombo);
    phasePanel.setBounds(Layout::bottomContent);
}

//==============================================================================
void NDuckAudioProcessorEditor::updateCenterView()
{
    const bool scope = isScopeView();
    curveEditor.setVisible(!scope);
    scopeView.setVisible(scope);

    for (auto* b : { &undoButton, &redoButton, &invertButton, &flipButton, &snapButton })
        b->setVisible(!scope);
    modeButtons.setVisible(!scope);
    rateBox.setVisible(!scope);
    for (auto* c : std::initializer_list<juce::Component*> { &phaseToggle, &phaseSlider, &phaseMinusButton, &phasePlusButton, &phaseMatchButton, &matchFreqSlider })
        c->setVisible(!scope);
    for (auto* b : { &scopeScButton, &scopePostButton, &scopeShapeButton, &freezeButton })
        b->setVisible(scope);
    for (auto& b : scopeWindowButtons)
        b.setVisible(scope);

    repaint();
}

void NDuckAudioProcessorEditor::setScopeWindow(int index)
{
    index = juce::jlimit(0, 3, index);
    setUiProperty("uiScopeWindow", index);
    const auto& window = kScopeWindows[static_cast<size_t>(index)];
    duckProcessor.getAnalysis().setScopeWindow(window.quarterNotes);
    scopeView.setBeatsInWindow(window.quarterNotes);
    scopeView.setWindowLabel(window.longLabel);
    for (int i = 0; i < 4; ++i)
        scopeWindowButtons[static_cast<size_t>(i)].setToggleState(i == index, juce::dontSendNotification);
}

void NDuckAudioProcessorEditor::updateHistoryButtons()
{
    undoButton.setEnabled(curveEditor.canUndo());
    redoButton.setEnabled(curveEditor.canRedo());
}

//==============================================================================
void NDuckAudioProcessorEditor::timerCallback()
{
    curveEditor.setDepth(duckProcessor.getParam(P::depth) * 0.01f * duckProcessor.getParam(P::mix) * 0.01f);
    if (scopeView.isVisible())
        scopeView.refresh();

    // Phase: live correlation, Phase Match progress and result.
    phaseStats = duckProcessor.getAnalysis().getPhaseStats();
    repaint(Layout::corrReadout);
    if (const auto result = duckProcessor.updatePhaseMatch(); result.isNotEmpty())
    {
        showMatchMessage(result);
        phasePanel.setMessage(result);
    }
    const bool listening = duckProcessor.isPhaseMatchListening();
    phaseMatchButton.setButtonText(listening ? juce::String(juce::roundToInt(duckProcessor.getPhaseMatchProgress() * 100.0f)) + " %" : juce::String("MATCH"));
    if (listening || matchMessage.isNotEmpty())
        repaint(Layout::matchOverlay.expanded(2));

    // Kick and bass behind the curve: averaged cycles, current rotation, gliding picture.
    curveBackground.update(duckProcessor.getAnalysis().getCurveScope(),
                           duckProcessor.getParam(P::rotateOn) > 0.5f, duckProcessor.getParam(P::rotateAngle));
    if (curveEditor.isVisible())
        curveEditor.repaint();

    duckProcessor.consumeTriggerFlash();
    duckProcessor.consumePeakDuckGain();
    phasePanel.refresh();

    refreshPresetDisplay();
}

void NDuckAudioProcessorEditor::changeListenerCallback(juce::ChangeBroadcaster*)
{
    curveEditor.setCurve(duckProcessor.getCurve());
    refreshPresetDisplay();
}

void NDuckAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    static constexpr std::array<const char*, 4> kLabels { "75%", "100%", "125%", "150%" };
    scaleIndex = juce::jlimit(0, static_cast<int>(kUiScales.size()) - 1, newScaleIndex);
    const float sc = kUiScales[static_cast<size_t>(scaleIndex)];
    scaleButton.setButtonText(kLabels[static_cast<size_t>(scaleIndex)]);
    setScaleFactor(sc);
    setSize(Layout::width, Layout::height);
    if (persist)
        nbundle::saveUiScale("nDuck", sc);
}

//==============================================================================
void NDuckAudioProcessorEditor::refreshPresetDisplay()
{
    auto name = duckProcessor.getCurrentPresetName();
    if (duckProcessor.isCurrentPresetDirty())
        name << " *";

    const bool isFactory = duckProcessor.isCurrentPresetFactory();
    const bool hasUserFile = (duckProcessor.getCurrentUserPresetFile() != juce::File());
    const juce::String tag = isFactory ? "FACTORY" : (hasUserFile ? "USER" : "CUSTOM");
    const juce::String detail = isFactory ? "Sidechain" : (hasUserFile ? "User" : "");

    presetDisplay.setContent(tag, name, detail, accent);

    const int slot = duckProcessor.getCurrentABSlot();
    abAButton.setToggleState(slot == 0, juce::dontSendNotification);
    abBButton.setToggleState(slot == 1, juce::dontSendNotification);
    abCopyButton.setButtonText(slot == 0 ? ">" : "<");
}

void NDuckAudioProcessorEditor::savePreset()
{
    auto initial = duckProcessor.getCurrentUserPresetFile();
    if (initial == juce::File())
        initial = duckProcessor.getUserPresetDirectory().getChildFile(duckProcessor.getCurrentPresetName() + ".nduckpreset");

    duckProcessor.getUserPresetDirectory().createDirectory();
    fileChooser = std::make_unique<juce::FileChooser>("Save nDuck preset", initial, "*.nduckpreset");
    juce::Component::SafePointer<NDuckAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                             [safeThis] (const juce::FileChooser& chooser)
    {
        if (safeThis == nullptr)
            return;

        const auto file = chooser.getResult();
        if (file == juce::File())
            return;

        juce::String error;
        if (!safeThis->duckProcessor.savePresetToFile(file, &error))
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "nDuck", error);

        if (safeThis->presetBrowser)
            safeThis->presetBrowser->refresh();
        safeThis->refreshPresetDisplay();
    });
}

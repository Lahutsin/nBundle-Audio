#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1100;
constexpr int kBaseHeight = 696;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };

void styleButton(juce::Button& b, const juce::String& accentHex, bool solidOn = false)
{
    b.getProperties().set("accent", accentHex);
    b.getProperties().set("solidOn", solidOn);
}

juce::String fmtBipolarPct(double val)
{
    const int iv = static_cast<int>(std::round(val));
    if (iv > 0) return "+" + juce::String(iv) + "%";
    return juce::String(iv) + "%";
}

juce::String fmtSemitones(double st)
{
    const juce::String prefix = (st > 0.05) ? "+" : "";
    return prefix + juce::String(st, 1) + " st";
}
} // namespace

// =============================================================================
// StageOledDisplay
// =============================================================================
StageOledDisplay::StageOledDisplay(NStageFXAudioProcessor& proc)
    : processor(proc)
{
}

void StageOledDisplay::updateData(const NStageFX::MeterSnapshot& meters)
{
    latestMeters = meters;
    processor.getDsp().copyWaveHistory(dryWave, wetWave);
    processor.getDsp().copyOverdubMask(overdubMask);
    repaint();
}

void StageOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    nbundle::theme::drawOledFrame(g, bounds, latestMeters.rampActive ? kEmerald : kGold, 7.0f);

    const auto inner = bounds.reduced(10.0f, 8.0f);
    const auto topRow = inner.withHeight(18.0f);

    const int macroMode = std::clamp(nbundle::dsp::loadInt(processor.getState(), NStageFX::params::kMacroMode, 3),
                                     0, NStageFX::params::kMacroModeCount - 1);
    const int bandMode  = std::clamp(nbundle::dsp::loadInt(processor.getState(), NStageFX::params::kBandMode, 0),
                                     0, NStageFX::params::kBandModeCount - 1);
    const bool isBuildUp = (macroMode < 5);

    // Beat pulse LED
    const float beatPulse = std::max(0.0f, 1.0f - latestMeters.beatPhase * 3.5f);
    g.setColour(kGold.withAlpha(0.25f + 0.75f * beatPulse));
    g.fillEllipse(topRow.getX(), topRow.getY() + 4.0f, 9.0f, 9.0f);

    g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    g.setColour(kTextMain);
    g.drawText(juce::String(latestMeters.effectiveBpm, 1) + " BPM",
               static_cast<int>(topRow.getX() + 14.0f), static_cast<int>(topRow.getY()), 70, 17,
               juce::Justification::centredLeft);

    g.setColour(isBuildUp ? kEmerald : kSky);
    g.drawText(juce::String(isBuildUp ? "BUILD: " : "BREAK: ") + NStageFX::params::kMacroModeNames[static_cast<size_t>(macroMode)],
               static_cast<int>(topRow.getX() + 88.0f), static_cast<int>(topRow.getY()), 148, 17,
               juce::Justification::centredLeft);

    g.setColour(kGold);
    g.drawText(juce::String("BAND: ") + NStageFX::params::kBandModeNames[static_cast<size_t>(bandMode)],
               static_cast<int>(topRow.getX() + 240.0f), static_cast<int>(topRow.getY()), 135, 17,
               juce::Justification::centredLeft);

    // Right status: Freeze / Ramp / Duck GR / Snapshot
    juce::String rightTag = "S" + juce::String(processor.getActiveSnapshot() + 1);
    juce::Colour rightCol = kTextMuted;
    if (latestMeters.exitActive)
    {
        rightTag = "EXIT ACTIVE";
        rightCol = kRedAlert;
    }
    else if (latestMeters.rampActive)
    {
        rightTag = "RAMP " + juce::String(static_cast<int>(std::round(latestMeters.rampProgress * 100.0f))) + "%";
        rightCol = kEmerald;
    }
    else if (latestMeters.freezeActive)
    {
        rightTag = "FROZEN";
        rightCol = kCyan;
    }
    else if (latestMeters.duckGrDb > 0.3f)
    {
        rightTag = "DUCK -" + juce::String(latestMeters.duckGrDb, 1) + " dB  |  S" + juce::String(processor.getActiveSnapshot() + 1);
        rightCol = kAmber;
    }
    g.setColour(rightCol);
    g.drawText(rightTag, static_cast<int>(topRow.getRight() - 155.0f), static_cast<int>(topRow.getY()), 155, 17,
               juce::Justification::centredRight);

    // Middle Waveform & 3-Band Mini Spectrum Area
    const auto midArea = juce::Rectangle<float>(inner.getX(), topRow.getBottom() + 4.0f,
                                                inner.getWidth(), inner.getHeight() - 40.0f);
    const auto bandMeterArea = midArea.withWidth(78.0f);
    const auto waveArea = midArea.withTrimmedLeft(86.0f);

    const std::array<float, 3> bLvls { latestMeters.bandLevelLow, latestMeters.bandLevelMid, latestMeters.bandLevelHigh };
    const std::array<juce::Colour, 3> bCols { kCoral, kGold, kSky };
    const std::array<const char*, 3> bLbls { "L", "M", "H" };
    const float bw = 18.0f;
    for (int b = 0; b < 3; ++b)
    {
        const float bx = bandMeterArea.getX() + static_cast<float>(b) * 26.0f;
        const float bh = bandMeterArea.getHeight() - 13.0f;
        g.setColour(juce::Colour(0xff1a1f2b));
        g.fillRoundedRectangle(bx, bandMeterArea.getY(), bw, bh, 3.0f);

        const float fillH = std::clamp(bLvls[static_cast<size_t>(b)], 0.0f, 1.0f) * bh;
        g.setColour(bCols[static_cast<size_t>(b)].withAlpha(0.85f));
        g.fillRoundedRectangle(bx, bandMeterArea.getY() + (bh - fillH), bw, fillH, 3.0f);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(bLbls[static_cast<size_t>(b)], static_cast<int>(bx), static_cast<int>(bandMeterArea.getBottom() - 12.0f),
                   static_cast<int>(bw), 12, juce::Justification::centred);
    }

    // Waveform plot grid
    g.setColour(juce::Colour(0xff181d27));
    g.drawHorizontalLine(static_cast<int>(waveArea.getCentreY()), waveArea.getX(), waveArea.getRight());
    for (int i = 1; i < 4; ++i)
    {
        const float gx = waveArea.getX() + waveArea.getWidth() * (static_cast<float>(i) / 4.0f);
        g.drawVerticalLine(static_cast<int>(gx), waveArea.getY(), waveArea.getBottom());
    }

    const float midY = waveArea.getCentreY();
    const float halfH = waveArea.getHeight() * 0.46f;
    const float stepX = waveArea.getWidth() / static_cast<float>(NStageFX::Processor::kWaveHistorySize - 1);

    juce::Path dryPath, wetPath;
    for (int i = 0; i < NStageFX::Processor::kWaveHistorySize; ++i)
    {
        const float x = waveArea.getX() + static_cast<float>(i) * stepX;
        const float dAmp = std::clamp(dryWave[static_cast<size_t>(i)], 0.0f, 1.0f) * halfH;
        const float wAmp = std::clamp(wetWave[static_cast<size_t>(i)], 0.0f, 1.0f) * halfH;
        if (i == 0)
        {
            dryPath.startNewSubPath(x, midY - dAmp);
            wetPath.startNewSubPath(x, midY - wAmp);
        }
        else
        {
            dryPath.lineTo(x, midY - dAmp);
            wetPath.lineTo(x, midY - wAmp);
        }
    }
    for (int i = NStageFX::Processor::kWaveHistorySize - 1; i >= 0; --i)
    {
        const float x = waveArea.getX() + static_cast<float>(i) * stepX;
        const float dAmp = std::clamp(dryWave[static_cast<size_t>(i)], 0.0f, 1.0f) * halfH;
        const float wAmp = std::clamp(wetWave[static_cast<size_t>(i)], 0.0f, 1.0f) * halfH;
        dryPath.lineTo(x, midY + dAmp);
        wetPath.lineTo(x, midY + wAmp);
    }
    dryPath.closeSubPath();
    wetPath.closeSubPath();

    g.setColour(kTextMuted.withAlpha(0.18f));
    g.fillPath(dryPath);

    const auto wetCol = latestMeters.exitActive ? kRedAlert : (latestMeters.freezeActive ? kCyan : kGold);
    g.setColour(wetCol.withAlpha(0.24f));
    g.fillPath(wetPath);
    g.setColour(wetCol.withAlpha(0.90f));
    g.strokePath(wetPath, juce::PathStrokeType(1.2f));

    // Ramp or Exit progress bar along bottom of waveArea
    if (latestMeters.rampActive)
    {
        g.setColour(kEmerald.withAlpha(0.90f));
        g.fillRoundedRectangle(waveArea.getX(), waveArea.getBottom() - 3.5f,
                               waveArea.getWidth() * std::clamp(latestMeters.rampProgress, 0.0f, 1.0f), 3.0f, 1.5f);
    }
    else if (latestMeters.exitActive)
    {
        g.setColour(kRedAlert.withAlpha(0.90f));
        g.fillRoundedRectangle(waveArea.getX(), waveArea.getBottom() - 3.5f,
                               waveArea.getWidth() * std::clamp(latestMeters.exitProgress, 0.0f, 1.0f), 3.0f, 1.5f);
    }

    // Bottom 32-step 1-Bar Overdub Loop Sequencer Strip
    const auto seqArea = juce::Rectangle<float>(inner.getX(), inner.getBottom() - 14.0f, inner.getWidth(), 13.0f);
    const float cellW = (seqArea.getWidth() - 56.0f) / static_cast<float>(NStageFX::Processor::kOverdubSteps);
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(latestMeters.overdubCount > 0 ? kGold : kTextDim);
    g.drawText("LOOP " + juce::String(latestMeters.overdubCount),
               static_cast<int>(seqArea.getX()), static_cast<int>(seqArea.getY()), 52, 13,
               juce::Justification::centredLeft);

    const float stripX = seqArea.getX() + 56.0f;
    for (int s = 0; s < NStageFX::Processor::kOverdubSteps; ++s)
    {
        const float cx = stripX + static_cast<float>(s) * cellW;
        const bool isBeatStart = (s % 8 == 0);
        const bool isPlayhead = (s == latestMeters.overdubStep);
        const bool hasHit = (overdubMask[static_cast<size_t>(s)] != 0);

        juce::Colour c = isBeatStart ? juce::Colour(0xff262d3d) : juce::Colour(0xff191e29);
        if (hasHit) c = kGold;
        if (isPlayhead) c = hasHit ? kGoldBright : kEmerald;

        g.setColour(c);
        g.fillRoundedRectangle(cx + 1.0f, seqArea.getY() + 2.0f, std::max(2.0f, cellW - 2.0f), seqArea.getHeight() - 4.0f, 1.5f);
    }
}

// =============================================================================
// PadTouchStrip
// =============================================================================
PadTouchStrip::PadTouchStrip(NStageFXAudioProcessor& proc)
    : processor(proc)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void PadTouchStrip::updateState(bool active, float pos, int div, bool overdubOn, int slotIdx)
{
    if (isActive == active && std::abs(posPct - pos) < 0.1f && activeDiv == div
        && overdubActive == overdubOn && currentSlot == slotIdx)
        return;
    isActive = active;
    posPct = pos;
    activeDiv = div;
    overdubActive = overdubOn;
    currentSlot = slotIdx;
    repaint();
}

void PadTouchStrip::setPosFromMouse(float x)
{
    const float norm = std::clamp(x / std::max(1.0f, static_cast<float>(getWidth())), 0.0f, 1.0f);
    nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kPadPos, norm * 100.0f);
    posPct = norm * 100.0f;
    activeDiv = NStageFX::params::padPosToDivIndex(posPct);
    repaint();
}

void PadTouchStrip::mouseDown(const juce::MouseEvent& e)
{
    auto& st = processor.getState();
    if (e.mods.isRightButtonDown())
    {
        const bool curHold = nbundle::dsp::loadBool(st, NStageFX::params::kPadHold, false);
        nbundle::dsp::setParamPlain(st, NStageFX::params::kPadHold, curHold ? 0.0f : 1.0f);
        setPosFromMouse(static_cast<float>(e.x));
        return;
    }
    dragging = true;
    if (auto* p = st.getParameter(NStageFX::params::kPadPos))    p->beginChangeGesture();
    if (auto* p = st.getParameter(NStageFX::params::kPadActive)) p->beginChangeGesture();
    setPosFromMouse(static_cast<float>(e.x));
    nbundle::dsp::setParamPlain(st, NStageFX::params::kPadActive, 1.0f);
    isActive = true;
    repaint();
}

void PadTouchStrip::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragging) return;
    setPosFromMouse(static_cast<float>(e.x));
}

void PadTouchStrip::mouseUp(const juce::MouseEvent&)
{
    if (!dragging) return;
    dragging = false;
    auto& st = processor.getState();
    nbundle::dsp::setParamPlain(st, NStageFX::params::kPadActive, 0.0f);
    if (auto* p = st.getParameter(NStageFX::params::kPadActive)) p->endChangeGesture();
    if (auto* p = st.getParameter(NStageFX::params::kPadPos))    p->endChangeGesture();
    isActive = nbundle::dsp::loadBool(st, NStageFX::params::kPadHold, false);
    repaint();
}

void PadTouchStrip::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto r = getLocalBounds().toFloat().reduced(0.5f);

    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.15f), r.getX(), r.getY(),
                                           kSurfaceWell.brighter(0.08f), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, 7.0f);

    const float zoneW = r.getWidth() / static_cast<float>(NStageFX::params::kPadDivCount);
    const auto activeCol = overdubActive ? kCoral : (currentSlot == NStageFX::params::SlotInRoll ? kSky : kGold);

    for (int z = 0; z < NStageFX::params::kPadDivCount; ++z)
    {
        const auto zr = juce::Rectangle<float>(r.getX() + static_cast<float>(z) * zoneW, r.getY(), zoneW, r.getHeight());
        const bool isCurrent = (z == activeDiv);

        if (isCurrent)
        {
            g.setColour(activeCol.withAlpha(isActive ? 0.30f : 0.10f));
            g.fillRoundedRectangle(zr.reduced(2.5f), 5.0f);
            if (isActive)
            {
                g.setColour(activeCol.withAlpha(0.85f));
                g.drawRoundedRectangle(zr.reduced(2.5f), 5.0f, 1.5f);
            }
        }

        if (z > 0)
        {
            g.setColour(kCardBorder.withAlpha(0.8f));
            g.drawVerticalLine(static_cast<int>(zr.getX()), r.getY() + 8.0f, r.getBottom() - 8.0f);
        }

        g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        g.setColour(isCurrent ? (isActive ? kTextMain : activeCol) : kTextMuted);
        g.drawText(NStageFX::params::kPadDivNames[static_cast<size_t>(z)], zr.toNearestInt(), juce::Justification::centred);
    }

    const float cx = r.getX() + std::clamp(posPct * 0.01f, 0.0f, 1.0f) * r.getWidth();
    g.setColour(activeCol.withAlpha(isActive ? 0.95f : 0.45f));
    g.fillRoundedRectangle(cx - 2.0f, r.getY() + 5.0f, 4.0f, r.getHeight() - 10.0f, 2.0f);

    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kTextDim);
    g.drawText("SLIDE TO ROLL  |  RIGHT-CLICK HOLD  |  DROP WAV ON SLOTS",
               r.toNearestInt().withTrimmedTop(r.toNearestInt().getHeight() - 16), juce::Justification::centred);

    g.setColour(isActive ? activeCol : kBorderLight.withAlpha(0.7f));
    g.drawRoundedRectangle(r, 7.0f, isActive ? 1.5f : 1.0f);
}

// =============================================================================
// ExitLeverComponent
// =============================================================================
ExitLeverComponent::ExitLeverComponent(NStageFXAudioProcessor& proc)
    : processor(proc)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void ExitLeverComponent::updateState(bool active, float prog, int modeIdx)
{
    if (isActive == active && std::abs(progress - prog) < 0.01f && mode == modeIdx)
        return;
    isActive = active;
    progress = prog;
    mode = modeIdx;
    repaint();
}

void ExitLeverComponent::mouseDown(const juce::MouseEvent& e)
{
    auto& st = processor.getState();
    if (e.mods.isRightButtonDown())
    {
        const bool cur = nbundle::dsp::loadBool(st, NStageFX::params::kExitTrigger, false);
        nbundle::dsp::setParamPlain(st, NStageFX::params::kExitTrigger, cur ? 0.0f : 1.0f);
        return;
    }
    mouseHeld = true;
    if (auto* p = st.getParameter(NStageFX::params::kExitTrigger)) p->beginChangeGesture();
    nbundle::dsp::setParamPlain(st, NStageFX::params::kExitTrigger, 1.0f);
    isActive = true;
    repaint();
}

void ExitLeverComponent::mouseUp(const juce::MouseEvent&)
{
    if (!mouseHeld) return;
    mouseHeld = false;
    auto& st = processor.getState();
    nbundle::dsp::setParamPlain(st, NStageFX::params::kExitTrigger, 0.0f);
    if (auto* p = st.getParameter(NStageFX::params::kExitTrigger)) p->endChangeGesture();
    isActive = false;
    repaint();
}

void ExitLeverComponent::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto r = getLocalBounds().toFloat().reduced(1.0f);

    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(isActive ? kRedAlert : kCardBorder);
    g.drawRoundedRectangle(r, 8.0f, isActive ? 1.6f : 1.0f);

    const auto track = r.withSizeKeepingCentre(14.0f, r.getHeight() - 26.0f);
    g.setColour(juce::Colour(0xff06080b));
    g.fillRoundedRectangle(track, 5.0f);

    const float capH = 38.0f;
    const float capY = isActive ? (r.getBottom() - capH - 10.0f) : (r.getY() + 10.0f);
    const auto cap = juce::Rectangle<float>(r.getX() + 10.0f, capY, r.getWidth() - 20.0f, capH);

    const auto capTop = isActive ? kRedAlert.brighter(0.15f) : juce::Colour(0xff32394a);
    const auto capBot = isActive ? kRedAlert.darker(0.35f)   : juce::Colour(0xff1b202b);
    g.setGradientFill(juce::ColourGradient(capTop, cap.getX(), cap.getY(), capBot, cap.getX(), cap.getBottom(), false));
    g.fillRoundedRectangle(cap, 6.0f);
    g.setColour(isActive ? kGoldBright : kBorderLight);
    g.drawRoundedRectangle(cap, 6.0f, 1.2f);

    g.setColour(juce::Colours::white.withAlpha(0.20f));
    g.drawHorizontalLine(static_cast<int>(cap.getY() + 7.0f), cap.getX() + 14.0f, cap.getRight() - 14.0f);
    g.drawHorizontalLine(static_cast<int>(cap.getBottom() - 7.0f), cap.getX() + 14.0f, cap.getRight() - 14.0f);

    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(isActive ? kTextMain : kGold);
    g.drawText(isActive ? "ACTIVE" : "PULL EXIT", cap.toNearestInt(), juce::Justification::centred);
}

// =============================================================================
// NStageFXAudioProcessorEditor
// =============================================================================
NStageFXAudioProcessorEditor::NStageFXAudioProcessorEditor(NStageFXAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);

    // Header Controls
    powerBtn.getProperties().set("powerIcon", true);
    styleButton(powerBtn, "42c288", false);
    addAndMakeVisible(powerBtn);

    prevPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        processor.setCurrentProgram((processor.getCurrentProgram() - 1 + n) % n);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
    };
    addAndMakeVisible(prevPresetBtn);

    nextPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        processor.setCurrentProgram((processor.getCurrentProgram() + 1) % n);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
    };
    addAndMakeVisible(nextPresetBtn);

    presetDisplay.onClick = [this] { if (presetBrowser) presetBrowser->open(); };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    // 4 Performance Snapshots S1..S4 (Left-click = Morph Recall, Right-click = Store)
    for (int i = 0; i < NStageFXAudioProcessor::kNumSnapshots; ++i)
    {
        auto& sb = snapshotBtns[static_cast<size_t>(i)];
        sb.setButtonText("S" + juce::String(i + 1));
        sb.setTooltip("Left-click: Morph to Scene " + juce::String(i + 1) + " | Right-click: Store current state");
        styleButton(sb, "42b8d4", false);
        sb.onClick = [this, i] { processor.recallSnapshot(i); refreshControlStates(); };
        sb.onRightClick = [this, i] { processor.storeSnapshot(i); refreshControlStates(); };
        addAndMakeVisible(sb);
    }

    styleButton(slotABtn, "eab354", true);
    styleButton(slotBBtn, "eab354", true);
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    styleButton(quantizeBtn, "42c288", false);
    styleButton(bpmSyncBtn, "4ea8e8", false);
    addAndMakeVisible(quantizeBtn);
    addAndMakeVisible(bpmSyncBtn);

    tapBtn.onClick = [this] { handleTapTempo(); };
    addAndMakeVisible(tapBtn);

    panicBtn.onClick = [this]
    {
        processor.getDsp().panicClear();
        nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kMacroAmount, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kMacroFreeze, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kRampTrigger, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kPadHold, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kPadActive, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kExitTrigger, 0.0f);
    };
    addAndMakeVisible(panicBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % static_cast<int>(kScales.size()), true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<StageOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    for (int i = 0; i < NStageFX::params::kDuckModeCount; ++i)
    {
        auto& btn = duckModeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NStageFX::params::kDuckModeNames[static_cast<size_t>(i)]);
        styleButton(btn, "f0a038", false);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kFxDuckMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }
    styleButton(monoSubBtn, "42c288", false);
    addAndMakeVisible(monoSubBtn);

    nbundle::configureRotary(inputGainSlider,  "eab354", true,  0.0);
    nbundle::configureRotary(fxDuckSlider,     "eab354", false, 25.0);
    nbundle::configureRotary(buildWidthSlider, "4ea8e8", false, 35.0);
    nbundle::configureRotary(mixSlider,        "eab354", false, 100.0);
    nbundle::configureRotary(outputGainSlider, "eab354", true,  0.0);
    nbundle::configureRotary(manualBpmSlider,  "4ea8e8", false, 128.0);
    addAndMakeVisible(inputGainSlider);
    addAndMakeVisible(fxDuckSlider);
    addAndMakeVisible(buildWidthSlider);
    addAndMakeVisible(mixSlider);
    addAndMakeVisible(outputGainSlider);
    addAndMakeVisible(manualBpmSlider);

    // Card 1: Band FX
    styleButton(bandOnBtn, "eab354", false);
    addAndMakeVisible(bandOnBtn);

    for (int i = 0; i < NStageFX::params::kBandModeCount; ++i)
    {
        auto& btn = bandModeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NStageFX::params::kBandModeNames[static_cast<size_t>(i)]);
        styleButton(btn, "eab354", false);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kBandMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    nbundle::configureRotary(bandLowSlider,  "e87b4a", true,  0.0);
    nbundle::configureRotary(bandMidSlider,  "eab354", true,  0.0);
    nbundle::configureRotary(bandHighSlider, "4ea8e8", true,  0.0);
    nbundle::configureRotary(bandSubSlider,  "eab354", false, 50.0);
    addAndMakeVisible(bandLowSlider);
    addAndMakeVisible(bandMidSlider);
    addAndMakeVisible(bandHighSlider);
    addAndMakeVisible(bandSubSlider);

    // Card 2: Macro FX + Freeze + Auto-Build Ramp
    styleButton(macroOnBtn, "eab354", false);
    styleButton(macroFreezeBtn, "4ea8e8", false);
    addAndMakeVisible(macroOnBtn);
    addAndMakeVisible(macroFreezeBtn);

    for (int i = 0; i < NStageFX::params::kMacroModeCount; ++i)
    {
        auto& btn = macroModeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NStageFX::params::kMacroModeNames[static_cast<size_t>(i)]);
        styleButton(btn, i < 5 ? "eab354" : "4ea8e8", false);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kMacroMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    nbundle::configureRotary(macroAmountSlider, "eab354", false, 0.0);
    macroAmountSlider.getProperties().set("hero", true);
    nbundle::configureRotary(macroSub1Slider,   "eab354", false, 50.0);
    nbundle::configureRotary(macroSub2Slider,   "4ea8e8", false, 50.0);
    addAndMakeVisible(macroAmountSlider);
    addAndMakeVisible(macroSub1Slider);
    addAndMakeVisible(macroSub2Slider);

    styleButton(rampTriggerBtn, "eab354", true);
    styleButton(rampAutoDropBtn, "e05252", false);
    styleButton(rampPadRollBtn, "eab354", false);
    addAndMakeVisible(rampTriggerBtn);
    addAndMakeVisible(rampAutoDropBtn);
    addAndMakeVisible(rampPadRollBtn);

    for (int i = 0; i < NStageFX::params::kRampBarsCount; ++i)
    {
        auto& btn = rampBarsBtns[static_cast<size_t>(i)];
        btn.setButtonText(NStageFX::params::kRampBarsNames[static_cast<size_t>(i)]);
        styleButton(btn, "eab354", false);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kRampBars, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }
    for (int i = 0; i < NStageFX::params::kRampCurveCount; ++i)
    {
        auto& btn = rampCurveBtns[static_cast<size_t>(i)];
        btn.setButtonText(NStageFX::params::kRampCurveNames[static_cast<size_t>(i)]);
        styleButton(btn, "eab354", false);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kRampCurve, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    // Card 3: Exit FX
    styleButton(exitAutoResetBtn, "eab354", false);
    addAndMakeVisible(exitAutoResetBtn);

    for (int i = 0; i < NStageFX::params::kExitModeCount; ++i)
    {
        auto& btn = exitModeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NStageFX::params::kExitModeNames[static_cast<size_t>(i)]);
        styleButton(btn, "e05252", false);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kExitMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    exitLever = std::make_unique<ExitLeverComponent>(processor);
    addAndMakeVisible(*exitLever);
    nbundle::configureRotary(exitTimeSlider, "e05252", false, 50.0);
    addAndMakeVisible(exitTimeSlider);

    // Card 4: Pad Roll + Shaper + Routing
    for (int i = 0; i < NStageFX::params::kPadSlotCount; ++i)
    {
        auto& btn = padSlotBtns[static_cast<size_t>(i)];
        btn.setButtonText(NStageFX::params::kPadSlotNames[static_cast<size_t>(i)]);
        styleButton(btn, i == 4 ? "4ea8e8" : "eab354", false);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kPadSlot, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    loadSampleBtn.onClick = [this] { loadCustomSampleDialog(); };
    resetSampleBtn.onClick = [this]
    {
        const int slot = nbundle::dsp::loadInt(processor.getState(), NStageFX::params::kPadSlot, 0);
        if (slot >= 0 && slot < 4)
            processor.clearCustomSampleSlot(slot);
        repaint(padCard);
    };
    styleButton(padRoutingBtn, "eab354", false);
    padRoutingBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NStageFX::params::kPadRouting, 0);
        nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kPadRouting, cur == 0 ? 1.0f : 0.0f);
        refreshControlStates();
    };
    addAndMakeVisible(loadSampleBtn);
    addAndMakeVisible(resetSampleBtn);
    addAndMakeVisible(padRoutingBtn);

    padTouchStrip = std::make_unique<PadTouchStrip>(processor);
    addAndMakeVisible(*padTouchStrip);

    nbundle::configureRotary(padPitchSlider, "eab354", true,  0.0);
    nbundle::configureRotary(padDecaySlider, "eab354", false, 100.0);
    nbundle::configureRotary(padToneSlider,  "4ea8e8", true,  0.0);
    nbundle::configureRotary(padLevelSlider, "eab354", false, 80.0);
    addAndMakeVisible(padPitchSlider);
    addAndMakeVisible(padDecaySlider);
    addAndMakeVisible(padToneSlider);
    addAndMakeVisible(padLevelSlider);

    for (auto* s : { &inputGainSlider, &fxDuckSlider, &buildWidthSlider, &mixSlider, &outputGainSlider, &manualBpmSlider,
                     &bandLowSlider, &bandMidSlider, &bandHighSlider, &bandSubSlider,
                     &macroAmountSlider, &macroSub1Slider, &macroSub2Slider, &exitTimeSlider,
                     &padPitchSlider, &padDecaySlider, &padToneSlider, &padLevelSlider })
    {
        s->onValueChange = [this] { repaint(); };
    }

    styleButton(padHoldBtn,    "eab354", false);
    styleButton(padOverdubBtn, "e87b4a", false);
    styleButton(padReverseBtn, "4ea8e8", false);
    addAndMakeVisible(padHoldBtn);
    addAndMakeVisible(padOverdubBtn);
    addAndMakeVisible(padReverseBtn);

    padClearDubBtn.onClick = [this] { processor.getDsp().clearOverdub(); };
    addAndMakeVisible(padClearDubBtn);

    // APVTS Attachments
    auto& apvts = processor.getState();
    powerAtt         = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kPower, powerBtn);
    quantizeAtt      = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kQuantize, quantizeBtn);
    bpmSyncAtt       = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kBpmSync, bpmSyncBtn);
    monoSubAtt       = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kMonoSub, monoSubBtn);
    bandOnAtt        = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kBandOn, bandOnBtn);
    macroOnAtt       = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kMacroOn, macroOnBtn);
    macroFreezeAtt   = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kMacroFreeze, macroFreezeBtn);
    rampTriggerAtt   = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kRampTrigger, rampTriggerBtn);
    rampAutoDropAtt  = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kRampAutoDrop, rampAutoDropBtn);
    rampPadRollAtt   = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kRampPadRoll, rampPadRollBtn);
    exitAutoResetAtt = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kExitAutoReset, exitAutoResetBtn);
    padHoldAtt       = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kPadHold, padHoldBtn);
    padOverdubAtt    = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kPadOverdub, padOverdubBtn);
    padReverseAtt    = std::make_unique<ButtonAttachment>(apvts, NStageFX::params::kPadReverse, padReverseBtn);

    inputGainAtt   = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kInputGain, inputGainSlider);
    fxDuckAtt      = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kFxDuck, fxDuckSlider);
    buildWidthAtt  = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kBuildWidth, buildWidthSlider);
    mixAtt         = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kMix, mixSlider);
    outputGainAtt  = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kOutputGain, outputGainSlider);
    manualBpmAtt   = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kManualBpm, manualBpmSlider);
    bandLowAtt     = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kBandLow, bandLowSlider);
    bandMidAtt     = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kBandMid, bandMidSlider);
    bandHighAtt    = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kBandHigh, bandHighSlider);
    bandSubAtt     = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kBandSub, bandSubSlider);
    macroAmountAtt = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kMacroAmount, macroAmountSlider);
    macroSub1Att   = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kMacroSub1, macroSub1Slider);
    macroSub2Att   = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kMacroSub2, macroSub2Slider);
    exitTimeAtt    = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kExitTime, exitTimeSlider);
    padPitchAtt    = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kPadPitch, padPitchSlider);
    padDecayAtt    = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kPadDecay, padDecaySlider);
    padToneAtt     = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kPadTone, padToneSlider);
    padLevelAtt    = std::make_unique<SliderAttachment>(apvts, NStageFX::params::kPadLevel, padLevelSlider);

    // Unified PresetBrowser overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nStageFX";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> out;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& fp = NStageFX::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = fp.name;
            e.category = fp.category;
            e.factoryIndex = i;
            out.push_back(std::move(e));
        }
        auto dir = getUserPresetDir();
        if (dir.isDirectory())
        {
            for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.xml"))
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                e.name = f.getFileNameWithoutExtension();
                e.category = nbundle::PresetBrowser::kUserCategory;
                e.isUser = true;
                e.file = f;
                out.push_back(std::move(e));
            }
        }
        return out;
    };
    adapter.getCurrentKey = [this]
    {
        if (currentUserPresetPath.isNotEmpty())
            return "user:" + currentUserPresetPath;
        return "factory:" + juce::String(processor.getCurrentProgram());
    };
    adapter.loadPreset = [this](const nbundle::PresetEntry& e, juce::String& statusOut)
    {
        if (e.isUser)
        {
            if (processor.loadPresetFromFile(e.file))
            {
                currentUserPresetPath = e.file.getFullPathName();
                updatePresetDisplay();
                refreshControlStates();
                statusOut = "Loaded " + e.name;
                return true;
            }
            return false;
        }
        processor.setCurrentProgram(e.factoryIndex);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
        statusOut = "Loaded " + e.name;
        return true;
    };
    adapter.onSaveAs = [this] { savePresetDialog(); };
    adapter.onInit = [this]
    {
        processor.initPreset();
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
    };
    adapter.importPreset = [this](const juce::File& f, juce::String& statusOut)
    {
        if (processor.loadPresetFromFile(f))
        {
            currentUserPresetPath = f.getFullPathName();
            updatePresetDisplay();
            refreshControlStates();
            statusOut = "Imported " + f.getFileNameWithoutExtension();
            return true;
        }
        return false;
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this] { updatePresetDisplay(); refreshControlStates(); };
    adapter.deletePreset = [](const nbundle::PresetEntry& e, juce::String& statusOut)
    {
        if (e.isUser && e.file.deleteFile())
        {
            statusOut = "Deleted " + e.name;
            return true;
        }
        return false;
    };
    adapter.renamePreset = [this](const nbundle::PresetEntry& e, const juce::String& newName, juce::String& statusOut)
    {
        if (!e.isUser) return false;
        auto target = e.file.getSiblingFile(newName + ".xml");
        if (e.file.moveFileTo(target))
        {
            if (currentUserPresetPath == e.file.getFullPathName())
                currentUserPresetPath = target.getFullPathName();
            statusOut = "Renamed to " + newName;
            return true;
        }
        return false;
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    const float savedScale = nbundle::loadSavedUiScale("nStageFX", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    applyUiScale(scaleIndex, false);

    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NStageFXAudioProcessorEditor::~NStageFXAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

bool NStageFXAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const auto ext = juce::File(f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aiff" || ext == ".aif" || ext == ".flac" || ext == ".mp3" || ext == ".ogg")
            return true;
    }
    return false;
}

void NStageFXAudioProcessorEditor::fileDragEnter(const juce::StringArray&, int, int)
{
    dragHoveringPad = true;
    repaint();
}

void NStageFXAudioProcessorEditor::fileDragExit(const juce::StringArray&)
{
    dragHoveringPad = false;
    repaint();
}

void NStageFXAudioProcessorEditor::filesDropped(const juce::StringArray& files, int x, int y)
{
    dragHoveringPad = false;
    if (files.isEmpty())
    {
        repaint();
        return;
    }

    int targetSlot = std::clamp(nbundle::dsp::loadInt(processor.getState(), NStageFX::params::kPadSlot, 0), 0, 3);
    for (int i = 0; i < 4; ++i)
    {
        if (padSlotBtns[static_cast<size_t>(i)].getBounds().contains(x, y))
        {
            targetSlot = i;
            nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kPadSlot, static_cast<float>(i));
            break;
        }
    }

    juce::File f(files[0]);
    if (f.existsAsFile())
        processor.loadCustomSampleFromFile(targetSlot, f);

    refreshControlStates();
}

juce::File NStageFXAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nStageFX")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NStageFXAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, static_cast<int>(kScales.size()) - 1);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(juce::String(static_cast<int>(std::round(sc * 100.0f))) + "%");
    setScaleFactor(sc);
    setSize(kBaseWidth, kBaseHeight);
    if (persist)
        nbundle::saveUiScale("nStageFX", sc);
}

void NStageFXAudioProcessorEditor::savePresetDialog()
{
    auto dir = getUserPresetDir();
    fileChooser = std::make_unique<juce::FileChooser>("Save nStageFX Preset", dir, "*.xml");
    juce::Component::SafePointer<NStageFXAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f != juce::File())
                                 {
                                     if (!f.hasFileExtension(".xml"))
                                         f = f.withFileExtension(".xml");
                                     if (safeThis->processor.savePresetToFile(f))
                                     {
                                         safeThis->currentUserPresetPath = f.getFullPathName();
                                         safeThis->updatePresetDisplay();
                                     }
                                 }
                             });
}

void NStageFXAudioProcessorEditor::loadCustomSampleDialog()
{
    const int slot = nbundle::dsp::loadInt(processor.getState(), NStageFX::params::kPadSlot, 0);
    if (slot < 0 || slot >= 4)
        return;
    fileChooser = std::make_unique<juce::FileChooser>("Load Custom Audio Sample for Pad Slot",
                                                      juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                      "*.wav;*.aiff;*.aif;*.flac;*.mp3;*.ogg");
    juce::Component::SafePointer<NStageFXAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis, slot](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f.existsAsFile())
                                 {
                                     safeThis->processor.loadCustomSampleFromFile(slot, f);
                                     safeThis->repaint(safeThis->padCard);
                                 }
                             });
}

void NStageFXAudioProcessorEditor::handleTapTempo()
{
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    if (lastTapTimeMs > 0.0 && (nowMs - lastTapTimeMs) < 2000.0)
    {
        const double diff = nowMs - lastTapTimeMs;
        tapIntervalsMs[static_cast<size_t>(tapCount % 4)] = diff;
        tapCount = std::min(tapCount + 1, 4);
        double sum = 0.0;
        for (int i = 0; i < tapCount; ++i)
            sum += tapIntervalsMs[static_cast<size_t>(i)];
        const double avgMs = sum / static_cast<double>(tapCount);
        const float bpm = static_cast<float>(std::clamp(60000.0 / avgMs, 60.0, 200.0));
        nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kBpmSync, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NStageFX::params::kManualBpm, bpm);
    }
    else
    {
        tapCount = 0;
    }
    lastTapTimeMs = nowMs;
}

void NStageFXAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NStageFXAudioProcessorEditor::refreshControlStates()
{
    auto& st = processor.getState();
    const int bandMode   = nbundle::dsp::loadInt(st, NStageFX::params::kBandMode, 0);
    const int macroMode  = nbundle::dsp::loadInt(st, NStageFX::params::kMacroMode, 3);
    const int exitMode   = nbundle::dsp::loadInt(st, NStageFX::params::kExitMode, 0);
    const int padSlot    = nbundle::dsp::loadInt(st, NStageFX::params::kPadSlot, 1);
    const int duckMode   = nbundle::dsp::loadInt(st, NStageFX::params::kFxDuckMode, 0);
    const int rampBars   = nbundle::dsp::loadInt(st, NStageFX::params::kRampBars, 1);
    const int rampCurve  = nbundle::dsp::loadInt(st, NStageFX::params::kRampCurve, 1);
    const int padRouting = nbundle::dsp::loadInt(st, NStageFX::params::kPadRouting, 0);

    for (int i = 0; i < NStageFX::params::kBandModeCount; ++i)
        bandModeBtns[static_cast<size_t>(i)].setToggleState(i == bandMode, juce::dontSendNotification);
    for (int i = 0; i < NStageFX::params::kMacroModeCount; ++i)
        macroModeBtns[static_cast<size_t>(i)].setToggleState(i == macroMode, juce::dontSendNotification);
    for (int i = 0; i < NStageFX::params::kExitModeCount; ++i)
        exitModeBtns[static_cast<size_t>(i)].setToggleState(i == exitMode, juce::dontSendNotification);
    for (int i = 0; i < NStageFX::params::kPadSlotCount; ++i)
        padSlotBtns[static_cast<size_t>(i)].setToggleState(i == padSlot, juce::dontSendNotification);
    for (int i = 0; i < NStageFX::params::kDuckModeCount; ++i)
        duckModeBtns[static_cast<size_t>(i)].setToggleState(i == duckMode, juce::dontSendNotification);
    for (int i = 0; i < NStageFX::params::kRampBarsCount; ++i)
        rampBarsBtns[static_cast<size_t>(i)].setToggleState(i == rampBars, juce::dontSendNotification);
    for (int i = 0; i < NStageFX::params::kRampCurveCount; ++i)
        rampCurveBtns[static_cast<size_t>(i)].setToggleState(i == rampCurve, juce::dontSendNotification);
    for (int i = 0; i < NStageFXAudioProcessor::kNumSnapshots; ++i)
        snapshotBtns[static_cast<size_t>(i)].setToggleState(i == processor.getActiveSnapshot(), juce::dontSendNotification);

    padRoutingBtn.setButtonText(NStageFX::params::kPadRoutingNames[static_cast<size_t>(padRouting)]);
    padRoutingBtn.setToggleState(padRouting == NStageFX::params::PadPostFx, juce::dontSendNotification);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);

    const bool syncOn = nbundle::dsp::loadBool(st, NStageFX::params::kBpmSync, true);
    manualBpmSlider.setEnabled(!syncOn);

    const bool isDrumSlot = (padSlot < 4);
    const bool hasCustom = isDrumSlot && processor.getDsp().hasCustomSample(padSlot);
    loadSampleBtn.setEnabled(isDrumSlot);
    resetSampleBtn.setEnabled(hasCustom);

    if (macroMode != lastMacroMode)
    {
        lastMacroMode = macroMode;
        repaint(macroCard);
    }
    if (padSlot != lastPadSlot || hasCustom != lastHasCustomSample)
    {
        lastPadSlot = padSlot;
        lastHasCustomSample = hasCustom;
        repaint(padCard);
    }
}

void NStageFXAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeters();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);

    meterBridge.setLevels(currentMeters.inDbL, currentMeters.inDbR,
                          currentMeters.outDbL, currentMeters.outDbR,
                          std::max(currentMeters.fxActivity, currentMeters.duckGrDb), true);

    auto& st = processor.getState();
    const float padPos = nbundle::dsp::loadFloat(st, NStageFX::params::kPadPos, 55.0f);
    const bool overdubOn = nbundle::dsp::loadBool(st, NStageFX::params::kPadOverdub, false);
    const int padSlot = nbundle::dsp::loadInt(st, NStageFX::params::kPadSlot, 1);
    const int exitMode = nbundle::dsp::loadInt(st, NStageFX::params::kExitMode, 0);

    if (padTouchStrip)
        padTouchStrip->updateState(currentMeters.padTriggered, padPos, currentMeters.activePadDiv, overdubOn, padSlot);
    if (exitLever)
        exitLever->updateState(currentMeters.exitActive, currentMeters.exitProgress, exitMode);

    refreshControlStates();
}

void NStageFXAudioProcessorEditor::resized()
{
    const int pad = 12;

    // Header Bar (y = 0..48)
    powerBtn.setBounds(144, 12, 26, 24);
    prevPresetBtn.setBounds(176, 12, 22, 24);
    presetDisplay.setBounds(200, 10, 232, 28);
    nextPresetBtn.setBounds(434, 12, 22, 24);
    savePresetBtn.setBounds(460, 12, 42, 24);

    // 4 Performance Snapshots S1..S4
    for (int i = 0; i < NStageFXAudioProcessor::kNumSnapshots; ++i)
        snapshotBtns[static_cast<size_t>(i)].setBounds(512 + i * 26, 12, 24, 24);

    slotABtn.setBounds(624, 12, 22, 24);
    copyABBtn.setBounds(648, 12, 18, 24);
    slotBBtn.setBounds(668, 12, 22, 24);
    undoBtn.setBounds(698, 12, 42, 24);
    redoBtn.setBounds(742, 12, 42, 24);

    quantizeBtn.setBounds(794, 12, 50, 24);
    bpmSyncBtn.setBounds(848, 12, 44, 24);
    tapBtn.setBounds(896, 12, 36, 24);
    panicBtn.setBounds(940, 12, 48, 24);
    scaleBtn.setBounds(kBaseWidth - 56, 12, 44, 24);

    // Upper Deck (y = 58..194, height = 136)
    const int upperY = 58;
    const int upperH = 136;
    oledDisplay->setBounds(pad, upperY, 558, upperH);
    upperGlobalCard = { pad + 568, upperY, 404, upperH };
    meterBridge.setBounds(kBaseWidth - pad - 94, upperY, 94, upperH);

    // Master / Dynamics controls inside upperGlobalCard
    const int dmW = 60;
    for (int i = 0; i < NStageFX::params::kDuckModeCount; ++i)
        duckModeBtns[static_cast<size_t>(i)].setBounds(upperGlobalCard.getX() + 130 + i * (dmW + 3), upperGlobalCard.getY() + 7, dmW, 20);
    monoSubBtn.setBounds(upperGlobalCard.getRight() - 78, upperGlobalCard.getY() + 7, 68, 20);

    const int gkY = upperGlobalCard.getY() + 50;
    const int gkS = 54;
    const int gkGap = 65;
    inputGainSlider.setBounds(upperGlobalCard.getX() + 12 + gkGap * 0,  gkY, gkS, gkS);
    fxDuckSlider.setBounds(upperGlobalCard.getX() + 12 + gkGap * 1,     gkY, gkS, gkS);
    buildWidthSlider.setBounds(upperGlobalCard.getX() + 12 + gkGap * 2, gkY, gkS, gkS);
    mixSlider.setBounds(upperGlobalCard.getX() + 12 + gkGap * 3,        gkY, gkS, gkS);
    outputGainSlider.setBounds(upperGlobalCard.getX() + 12 + gkGap * 4, gkY, gkS, gkS);
    manualBpmSlider.setBounds(upperGlobalCard.getX() + 12 + gkGap * 5,  gkY, gkS, gkS);

    // Row 1 Performance Cards (y = 204..488, height = 284)
    const int r1Y = 204;
    const int r1H = 284;
    bandCard  = { pad,       r1Y, 344, r1H };
    macroCard = { pad + 354, r1Y, 502, r1H };
    exitCard  = { pad + 866, r1Y, kBaseWidth - pad * 2 - 866, r1H };

    // Band FX Layout
    bandOnBtn.setBounds(bandCard.getRight() - 44, bandCard.getY() + 7, 34, 20);
    const int bmW = (bandCard.getWidth() - 28) / 3;
    for (int i = 0; i < 3; ++i)
        bandModeBtns[static_cast<size_t>(i)].setBounds(bandCard.getX() + 10 + i * (bmW + 4), bandCard.getY() + 36, bmW, 24);

    const int bkY = bandCard.getY() + 86;
    const int bkS = 72;
    bandLowSlider.setBounds(bandCard.getX() + 24,  bkY, bkS, bkS);
    bandMidSlider.setBounds(bandCard.getX() + 136, bkY, bkS, bkS);
    bandHighSlider.setBounds(bandCard.getX() + 248, bkY, bkS, bkS);
    bandSubSlider.setBounds(bandCard.getCentreX() - 28, bandCard.getBottom() - 78, 56, 56);

    // Macro FX Layout
    macroOnBtn.setBounds(macroCard.getRight() - 44, macroCard.getY() + 7, 34, 20);
    macroFreezeBtn.setBounds(macroCard.getRight() - 104, macroCard.getY() + 7, 56, 20);

    const int mmW = (macroCard.getWidth() - 36) / 5;
    for (int i = 0; i < 5; ++i)
    {
        macroModeBtns[static_cast<size_t>(i)].setBounds(macroCard.getX() + 10 + i * (mmW + 4), macroCard.getY() + 36, mmW, 24);
        macroModeBtns[static_cast<size_t>(i + 5)].setBounds(macroCard.getX() + 10 + i * (mmW + 4), macroCard.getBottom() - 68, mmW, 24);
    }
    const int mCenterX = macroCard.getCentreX();
    const int mCenterY = macroCard.getY() + 138;
    macroAmountSlider.setBounds(mCenterX - 50, mCenterY - 50, 100, 100);
    macroSub1Slider.setBounds(macroCard.getX() + 52, mCenterY - 32, 64, 64);
    macroSub2Slider.setBounds(macroCard.getRight() - 116, mCenterY - 32, 64, 64);

    // Auto-Build Ramp Sub-Bar at bottom of Macro card
    const int rampY = macroCard.getBottom() - 34;
    int rx = macroCard.getX() + 10;
    rampTriggerBtn.setBounds(rx, rampY, 82, 24); rx += 88;
    for (int i = 0; i < NStageFX::params::kRampBarsCount; ++i)
    {
        rampBarsBtns[static_cast<size_t>(i)].setBounds(rx, rampY, 32, 24);
        rx += 34;
    }
    rx += 4;
    for (int i = 0; i < NStageFX::params::kRampCurveCount; ++i)
    {
        rampCurveBtns[static_cast<size_t>(i)].setBounds(rx, rampY, 44, 24);
        rx += 46;
    }
    rx += 4;
    rampAutoDropBtn.setBounds(rx, rampY, 48, 24); rx += 50;
    rampPadRollBtn.setBounds(rx, rampY, 48, 24);

    // Exit FX Layout
    exitAutoResetBtn.setBounds(exitCard.getRight() - 74, exitCard.getY() + 7, 64, 20);
    const int emW = (exitCard.getWidth() - 28) / 3;
    for (int i = 0; i < 3; ++i)
        exitModeBtns[static_cast<size_t>(i)].setBounds(exitCard.getX() + 10 + i * (emW + 4), exitCard.getY() + 36, emW, 24);

    exitLever->setBounds(exitCard.getX() + 16, exitCard.getY() + 78, 92, 184);
    exitTimeSlider.setBounds(exitCard.getRight() - 84, exitCard.getY() + 132, 68, 68);

    // Row 2: Pad Roll Card (y = 498..684, height = 186)
    padCard = { pad, 498, kBaseWidth - pad * 2, kBaseHeight - 498 - pad };

    const int psX = padCard.getX() + 12;
    const int psY = padCard.getY() + 34;
    for (int i = 0; i < 4; ++i)
        padSlotBtns[static_cast<size_t>(i)].setBounds(psX + (i % 2) * 90, psY + (i / 2) * 32, 84, 26);
    padSlotBtns[4].setBounds(psX, psY + 64, 174, 26);
    loadSampleBtn.setBounds(psX,       psY + 100, 56, 24);
    resetSampleBtn.setBounds(psX + 60, psY + 100, 42, 24);
    padRoutingBtn.setBounds(psX + 106, psY + 100, 68, 24);

    // Center: Huge Interactive Touch Strip
    padTouchStrip->setBounds(psX + 188, padCard.getY() + 36, 534, 130);

    // Right: 4 Compact Shaper Knobs + 4 Performance Buttons
    const int prX = psX + 736;
    const int pkS = 56;
    const int pkGap = 78;
    padPitchSlider.setBounds(prX + 14 + pkGap * 0, padCard.getY() + 48, pkS, pkS);
    padDecaySlider.setBounds(prX + 14 + pkGap * 1, padCard.getY() + 48, pkS, pkS);
    padToneSlider.setBounds(prX + 14 + pkGap * 2,  padCard.getY() + 48, pkS, pkS);
    padLevelSlider.setBounds(prX + 14 + pkGap * 3, padCard.getY() + 48, pkS, pkS);

    const int pbY = padCard.getBottom() - 38;
    padHoldBtn.setBounds(prX + 10,       pbY, 68, 24);
    padOverdubBtn.setBounds(prX + 82,    pbY, 78, 24);
    padReverseBtn.setBounds(prX + 164,   pbY, 56, 24);
    padClearDubBtn.setBounds(prX + 224,  pbY, 82, 24);

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds());
}

void NStageFXAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header Bar
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseWidth, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseWidth));

    drawBrandBadge(g, { 14, 6, 124, 36 }, "nStageFX", "PERFORMANCE MULTI-FX");

    // Draw Module Cards (Obsidian & Champagne Gold discipline)
    nbundle::drawCard(g, upperGlobalCard, "MASTER / DUCK", kGold);
    nbundle::drawCard(g, bandCard,  "BAND FX  |  3-BAND ISOLATOR", kGold);
    nbundle::drawCard(g, macroCard, "MACRO FX  |  BUILD-UP / BREAK-DOWN", kGold);
    nbundle::drawCard(g, exitCard,  "EXIT FX  |  BAIL-OUT", kRedAlert);
    nbundle::drawCard(g, padCard,   "PAD ROLL  |  SAMPLER & LIVE OVERDUB", dragHoveringPad ? kGoldBright : kGold);

    if (dragHoveringPad)
    {
        g.setColour(kGold.withAlpha(0.75f));
        g.drawRoundedRectangle(padCard.toFloat().reduced(1.5f), 7.0f, 2.0f);
    }

    const int macroMode = nbundle::dsp::loadInt(processor.getState(), NStageFX::params::kMacroMode, 3);
    juce::String sub1Lbl = "TIME", sub2Lbl = "CHAR";
    if (macroMode == NStageFX::params::MacroNoise)       { sub1Lbl = "RATE";  sub2Lbl = "RESO"; }
    else if (macroMode == NStageFX::params::MacroEcho)   { sub1Lbl = "TIME";  sub2Lbl = "WIDTH"; }
    else if (macroMode == NStageFX::params::MacroBpfEcho || macroMode == NStageFX::params::MacroHpfEcho || macroMode == NStageFX::params::MacroLpfEcho)
                                                         { sub1Lbl = "TIME";  sub2Lbl = "RESO"; }
    else if (macroMode == NStageFX::params::MacroSpiralUp || macroMode == NStageFX::params::MacroSpiralDown)
                                                         { sub1Lbl = "TIME";  sub2Lbl = "PITCH"; }
    else if (macroMode == NStageFX::params::MacroReverbUp || macroMode == NStageFX::params::MacroReverbDown)
                                                         { sub1Lbl = "DECAY"; sub2Lbl = "PITCH"; }
    else if (macroMode == NStageFX::params::MacroCrushEcho)
                                                         { sub1Lbl = "TIME";  sub2Lbl = "CRUSH"; }

    // Draw all Knob Readouts
    nbundle::drawKnobReadout(g, inputGainSlider,  "INPUT",  nbundle::fmtDb(inputGainSlider.getValue()));
    nbundle::drawKnobReadout(g, fxDuckSlider,     "DUCK",   nbundle::fmtPct(fxDuckSlider.getValue()));
    nbundle::drawKnobReadout(g, buildWidthSlider, "WIDTH",  nbundle::fmtPct(buildWidthSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,        "MIX",    nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputGainSlider, "OUTPUT", nbundle::fmtDb(outputGainSlider.getValue()));
    nbundle::drawKnobReadout(g, manualBpmSlider,  "BPM",    juce::String(manualBpmSlider.getValue(), 1));

    nbundle::drawKnobReadout(g, bandLowSlider,  "LOW",  fmtBipolarPct(bandLowSlider.getValue()));
    nbundle::drawKnobReadout(g, bandMidSlider,  "MID",  fmtBipolarPct(bandMidSlider.getValue()));
    nbundle::drawKnobReadout(g, bandHighSlider, "HIGH", fmtBipolarPct(bandHighSlider.getValue()));
    nbundle::drawKnobReadout(g, bandSubSlider,  "SUB",  nbundle::fmtPct(bandSubSlider.getValue()));

    nbundle::drawKnobReadout(g, macroAmountSlider, "MACRO", nbundle::fmtPct(macroAmountSlider.getValue()));
    nbundle::drawKnobReadout(g, macroSub1Slider,   sub1Lbl, nbundle::fmtPct(macroSub1Slider.getValue()));
    nbundle::drawKnobReadout(g, macroSub2Slider,   sub2Lbl, nbundle::fmtPct(macroSub2Slider.getValue()));

    nbundle::drawKnobReadout(g, exitTimeSlider, "TIME",  nbundle::fmtPct(exitTimeSlider.getValue()));

    nbundle::drawKnobReadout(g, padPitchSlider, "PITCH", fmtSemitones(padPitchSlider.getValue()));
    nbundle::drawKnobReadout(g, padDecaySlider, "DECAY", nbundle::fmtPct(padDecaySlider.getValue()));
    nbundle::drawKnobReadout(g, padToneSlider,  "TONE",  fmtBipolarPct(padToneSlider.getValue()));
    nbundle::drawKnobReadout(g, padLevelSlider, "LEVEL", nbundle::fmtPct(padLevelSlider.getValue()));

    // Active sample name in Pad card header
    const int padSlot = nbundle::dsp::loadInt(processor.getState(), NStageFX::params::kPadSlot, 1);
    const auto sampleName = processor.getDsp().getSlotSampleName(padSlot);
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(processor.getDsp().hasCustomSample(padSlot) ? kSky : kTextDim);
    g.drawText("SOURCE: " + sampleName, padCard.getX() + 260, padCard.getY() + 8, 280, 16, juce::Justification::centredLeft);
}

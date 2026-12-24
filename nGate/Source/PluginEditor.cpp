#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseW = 1020;
constexpr int kBaseH = 560;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };
} // namespace

//==============================================================================
// GateOledDisplay
//==============================================================================
GateOledDisplay::GateOledDisplay(NGateAudioProcessor& proc)
    : processor(proc)
{
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    setTooltip("Drag vertically to adjust Threshold. Hold Shift or drag the lower line to adjust Hysteresis.");
}

GateOledDisplay::~GateOledDisplay()
{
    if (activeDragParam != nullptr)
    {
        activeDragParam->endChangeGesture();
        activeDragParam = nullptr;
    }
}

void GateOledDisplay::updateData(const NGate::MeterSnapshot& meters)
{
    latestMeters = meters;
    history = processor.getDsp().getHistory();
    repaint();
}

juce::Rectangle<float> GateOledDisplay::getPlotArea() const noexcept
{
    const auto b = getLocalBounds().toFloat();
    return { 40.0f, 34.0f, b.getWidth() - 52.0f, b.getHeight() - 44.0f };
}

float GateOledDisplay::dbToY(float db, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((db + 80.0f) / 80.0f, 0.0f, 1.0f);
    return plot.getBottom() - norm * plot.getHeight();
}

float GateOledDisplay::yToDb(float y, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((plot.getBottom() - y) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);
    return -80.0f + norm * 80.0f;
}

GateOledDisplay::DragTarget GateOledDisplay::hitTestTarget(const juce::MouseEvent& e) const noexcept
{
    const auto plot = getPlotArea();
    if (!plot.expanded(6.0f).contains(e.position))
        return DragTarget::None;

    auto& apvts = processor.getState();
    const int mode = nbundle::dsp::loadInt(apvts, NGate::params::kMode, 0);
    if (mode != NGate::params::kUpwardExp)
    {
        const float threshDb = nbundle::dsp::loadFloat(apvts, NGate::params::kThreshold, -36.0f);
        const float hystDb   = nbundle::dsp::loadFloat(apvts, NGate::params::kHysteresis, 4.0f);
        const float threshY  = dbToY(threshDb, plot);
        const float closeY   = dbToY(threshDb - hystDb, plot);

        if (e.mods.isShiftDown())
            return DragTarget::Hysteresis;

        if (hystDb > 0.1f && std::abs(e.position.y - closeY) <= 7.0f
            && std::abs(e.position.y - closeY) < std::abs(e.position.y - threshY))
        {
            return DragTarget::Hysteresis;
        }
    }

    return DragTarget::Threshold;
}

void GateOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const auto nextHover = hitTestTarget(e);
    setMouseCursor(nextHover != DragTarget::None ? juce::MouseCursor::UpDownResizeCursor
                                                 : juce::MouseCursor::NormalCursor);
    if (nextHover != hoverTarget)
    {
        hoverTarget = nextHover;
        repaint();
    }
}

void GateOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    if (activeDragParam != nullptr)
    {
        activeDragParam->endChangeGesture();
        activeDragParam = nullptr;
    }

    dragTarget = hitTestTarget(e);
    auto& apvts = processor.getState();
    if (dragTarget == DragTarget::Threshold)
    {
        if (auto* p = apvts.getParameter(NGate::params::kThreshold))
        {
            p->beginChangeGesture();
            activeDragParam = p;
            p->setValueNotifyingHost(p->convertTo0to1(yToDb(e.position.y, getPlotArea())));
        }
    }
    else if (dragTarget == DragTarget::Hysteresis)
    {
        dragStartY = e.position.y;
        dragStartHystDb = nbundle::dsp::loadFloat(apvts, NGate::params::kHysteresis, 4.0f);
        if (auto* p = apvts.getParameter(NGate::params::kHysteresis))
        {
            p->beginChangeGesture();
            activeDragParam = p;
        }
    }
}

void GateOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    if (dragTarget == DragTarget::Threshold && activeDragParam != nullptr)
    {
        activeDragParam->setValueNotifyingHost(activeDragParam->convertTo0to1(yToDb(e.position.y, plot)));
    }
    else if (dragTarget == DragTarget::Hysteresis && activeDragParam != nullptr)
    {
        const float deltaDb = (e.position.y - dragStartY) * (80.0f / std::max(1.0f, plot.getHeight()));
        const float newHyst = std::clamp(dragStartHystDb + deltaDb, 0.0f, 18.0f);
        activeDragParam->setValueNotifyingHost(activeDragParam->convertTo0to1(newHyst));
    }
}

void GateOledDisplay::mouseUp(const juce::MouseEvent& e)
{
    if (activeDragParam != nullptr)
    {
        activeDragParam->endChangeGesture();
        activeDragParam = nullptr;
    }
    dragTarget = DragTarget::None;
    hoverTarget = hitTestTarget(e);
    repaint();
}

void GateOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (dragTarget == DragTarget::None && hoverTarget != DragTarget::None)
    {
        hoverTarget = DragTarget::None;
        repaint();
    }
}

void GateOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();

    // Recessed OLED well (v2 tactile OLED frame)
    drawOledFrame(g, b, kGold, 7.0f);

    auto& apvts = processor.getState();
    const int mode = nbundle::dsp::loadInt(apvts, NGate::params::kMode, 0);
    const float threshDb = nbundle::dsp::loadFloat(apvts, NGate::params::kThreshold, -36.0f);
    const float hystDb   = nbundle::dsp::loadFloat(apvts, NGate::params::kHysteresis, 4.0f);
    const bool scListen  = nbundle::dsp::loadBool(apvts, NGate::params::kScListen, false);
    const bool extSc     = nbundle::dsp::loadBool(apvts, NGate::params::kExtSc, false);
    const bool delta     = nbundle::dsp::loadBool(apvts, NGate::params::kDelta, false);
    const int stereoMode = std::clamp(nbundle::dsp::loadInt(apvts, NGate::params::kStereoMode, 0), 0, NGate::params::kStereoModeCount - 1);
    const int trigMode   = std::clamp(nbundle::dsp::loadInt(apvts, NGate::params::kTrigMode, 0), 0, NGate::params::kTrigModeCount - 1);
    const bool splitGate = nbundle::dsp::loadBool(apvts, NGate::params::kSplitGate, false);
    const float splitHz  = nbundle::dsp::loadFloat(apvts, NGate::params::kSplitFreq, 800.0f);
    const bool midiTrig  = nbundle::dsp::loadBool(apvts, NGate::params::kMidiTrigger, false);
    const bool midiOutOn = nbundle::dsp::loadBool(apvts, NGate::params::kMidiOut, false);

    // Top OLED status strip
    const auto modeName = juce::String(NGate::params::kModeNames[static_cast<size_t>(std::clamp(mode, 0, NGate::params::kModeCount - 1))]);
    juce::Colour modeColour = kGold;
    if (mode == NGate::params::kExpander) modeColour = kSky;
    else if (mode == NGate::params::kUpwardExp) modeColour = kEmerald;
    else if (mode == NGate::params::kDuckGate) modeColour = kCoral;

    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    const int modeW = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), modeName) + 14;
    const auto modeRect = juce::Rectangle<float>(10.0f, 7.0f, static_cast<float>(modeW), 18.0f);
    g.setColour(modeColour.withAlpha(0.18f));
    g.fillRoundedRectangle(modeRect, 4.0f);
    g.setColour(modeColour.withAlpha(0.65f));
    g.drawRoundedRectangle(modeRect, 4.0f, 1.0f);
    g.setColour(modeColour.brighter(0.2f));
    g.drawText(modeName, modeRect, juce::Justification::centred);

    // Gate state pill
    juce::String stateStr = "CLOSED";
    juce::Colour stateCol = kTextMuted;
    if (mode == NGate::params::kUpwardExp)
    {
        stateStr = (latestMeters.signedGainDb > 0.2f) ? "LIFTING" : "UNITY";
        stateCol = (latestMeters.signedGainDb > 0.2f) ? kEmerald : kTextMuted;
    }
    else if (mode == NGate::params::kDuckGate)
    {
        stateStr = (latestMeters.gateState == 1) ? "DUCKING" : (latestMeters.gateState == 2 ? "HOLD" : "OPEN");
        stateCol = (latestMeters.gateState != 0) ? kCoral : kEmerald;
    }
    else
    {
        if (latestMeters.gateState == 1) { stateStr = "OPEN"; stateCol = kEmerald; }
        else if (latestMeters.gateState == 2) { stateStr = "HOLD"; stateCol = kAmber; }
    }

    const int stateW = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), stateStr) + 14;
    const auto stateRect = juce::Rectangle<float>(modeRect.getRight() + 6.0f, 7.0f, static_cast<float>(stateW), 18.0f);
    g.setColour(stateCol.withAlpha(0.16f));
    g.fillRoundedRectangle(stateRect, 4.0f);
    g.setColour(stateCol.withAlpha(0.60f));
    g.drawRoundedRectangle(stateRect, 4.0f, 1.0f);
    g.setColour(stateCol.brighter(0.15f));
    g.drawText(stateStr, stateRect, juce::Justification::centred);

    float badgeRight = stateRect.getRight();
    if (scListen)
    {
        const auto scRect = juce::Rectangle<float>(badgeRight + 6.0f, 7.0f, 68.0f, 18.0f);
        g.setColour(kCyan.withAlpha(0.20f));
        g.fillRoundedRectangle(scRect, 4.0f);
        g.setColour(kCyan);
        g.drawRoundedRectangle(scRect, 4.0f, 1.0f);
        g.drawText("SC KEY", scRect, juce::Justification::centred);
        badgeRight = scRect.getRight();
    }
    if (extSc)
    {
        const auto extRect = juce::Rectangle<float>(badgeRight + 6.0f, 7.0f, 54.0f, 18.0f);
        g.setColour(kModAccent.withAlpha(0.20f));
        g.fillRoundedRectangle(extRect, 4.0f);
        g.setColour(kModAccent);
        g.drawRoundedRectangle(extRect, 4.0f, 1.0f);
        g.drawText("EXT SC", extRect, juce::Justification::centred);
        badgeRight = extRect.getRight();
    }
    if (delta)
    {
        const auto deltaRect = juce::Rectangle<float>(badgeRight + 6.0f, 7.0f, 52.0f, 18.0f);
        g.setColour(kCoral.withAlpha(0.20f));
        g.fillRoundedRectangle(deltaRect, 4.0f);
        g.setColour(kCoral);
        g.drawRoundedRectangle(deltaRect, 4.0f, 1.0f);
        g.drawText("DELTA", deltaRect, juce::Justification::centred);
        badgeRight = deltaRect.getRight();
    }
    if (stereoMode != NGate::params::kLinked)
    {
        const juce::String stText = (stereoMode == NGate::params::kDualMono) ? "DUAL" : "M-S";
        const float stW = (stereoMode == NGate::params::kDualMono) ? 44.0f : 36.0f;
        const auto stRect = juce::Rectangle<float>(badgeRight + 6.0f, 7.0f, stW, 18.0f);
        g.setColour(kSky.withAlpha(0.20f));
        g.fillRoundedRectangle(stRect, 4.0f);
        g.setColour(kSky);
        g.drawRoundedRectangle(stRect, 4.0f, 1.0f);
        g.drawText(stText, stRect, juce::Justification::centred);
        badgeRight = stRect.getRight();
    }
    if (midiTrig)
    {
        const auto mRect = juce::Rectangle<float>(badgeRight + 6.0f, 7.0f, 58.0f, 18.0f);
        g.setColour(kGold.withAlpha(0.20f));
        g.fillRoundedRectangle(mRect, 4.0f);
        g.setColour(kGold);
        g.drawRoundedRectangle(mRect, 4.0f, 1.0f);
        g.drawText("MIDI IN", mRect, juce::Justification::centred);
        badgeRight = mRect.getRight();
    }
    if (midiOutOn)
    {
        const auto moRect = juce::Rectangle<float>(badgeRight + 6.0f, 7.0f, 64.0f, 18.0f);
        g.setColour(kEmerald.withAlpha(0.20f));
        g.fillRoundedRectangle(moRect, 4.0f);
        g.setColour(kEmerald);
        g.drawRoundedRectangle(moRect, 4.0f, 1.0f);
        g.drawText("MIDI OUT", moRect, juce::Justification::centred);
        badgeRight = moRect.getRight();
    }
    if (trigMode == NGate::params::kTrigTransient)
    {
        const auto trRect = juce::Rectangle<float>(badgeRight + 6.0f, 7.0f, 72.0f, 18.0f);
        g.setColour(kAmber.withAlpha(0.20f));
        g.fillRoundedRectangle(trRect, 4.0f);
        g.setColour(kAmber);
        g.drawRoundedRectangle(trRect, 4.0f, 1.0f);
        g.drawText("TRANSIENT", trRect, juce::Justification::centred);
        badgeRight = trRect.getRight();
    }
    if (splitGate)
    {
        const juce::String spText = "SPLIT " + nbundle::fmtFreq(splitHz);
        const int spW = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), spText) + 12;
        const auto spRect = juce::Rectangle<float>(badgeRight + 6.0f, 7.0f, static_cast<float>(spW), 18.0f);
        g.setColour(kModAccent.withAlpha(0.20f));
        g.fillRoundedRectangle(spRect, 4.0f);
        g.setColour(kModAccent);
        g.drawRoundedRectangle(spRect, 4.0f, 1.0f);
        g.drawText(spText, spRect, juce::Justification::centred);
        badgeRight = spRect.getRight();
    }

    // Top-right telemetry
    const juce::String telemetry = "KEY " + nbundle::fmtDb(latestMeters.keyDb, false)
                                 + "   |   GAIN " + nbundle::fmtDb(latestMeters.signedGainDb, true)
                                 + "   |   THRESH " + nbundle::fmtDb(threshDb, false)
                                 + "   |   HYST " + nbundle::fmtDb(hystDb, false);
    g.setFont(makeMonoFont(10.0f));
    g.setColour(kTextMuted);
    g.drawText(telemetry, static_cast<int>(badgeRight + 16), 7, getWidth() - static_cast<int>(badgeRight) - 28, 18,
               juce::Justification::centredRight);

    // Plot area
    const auto plot = getPlotArea();
    g.setColour(juce::Colour(0xff07090c));
    g.fillRoundedRectangle(plot, 4.0f);

    // dB Grid lines
    constexpr std::array<float, 6> kGridDbs { -12.0f, -24.0f, -36.0f, -48.0f, -60.0f, -72.0f };
    g.setFont(juce::Font(juce::FontOptions(9.0f)));
    for (float db : kGridDbs)
    {
        const float y = dbToY(db, plot);
        g.setColour(kCardBorder.withAlpha(0.55f));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
        g.setColour(kTextDim);
        g.drawText(juce::String(static_cast<int>(db)), 4, juce::roundToInt(y) - 6, 32, 12,
                   juce::Justification::centredRight);
    }

    // Hysteresis band below threshold (when mode != Upward Exp)
    const float threshY = dbToY(threshDb, plot);
    const float closeY  = dbToY(threshDb - hystDb, plot);
    const bool hystActive = (hoverTarget == DragTarget::Hysteresis || dragTarget == DragTarget::Hysteresis);
    if (mode != NGate::params::kUpwardExp && (hystDb > 0.1f || hystActive))
    {
        const auto hystBand = juce::Rectangle<float>(plot.getX(), threshY, plot.getWidth(), std::max(1.0f, closeY - threshY));
        g.setColour(modeColour.withAlpha(hystActive ? 0.14f : 0.08f));
        g.fillRect(hystBand);
        g.setColour(modeColour.withAlpha(hystActive ? 0.85f : 0.32f));
        g.drawHorizontalLine(juce::roundToInt(closeY), plot.getX(), plot.getRight());
    }

    // Scrolling waveforms & envelope trace
    const int n = NGate::Processor::kHistorySize;
    const float dx = plot.getWidth() / static_cast<float>(std::max(1, n - 1));

    juce::Path inPath, outPath, envPath;
    inPath.startNewSubPath(plot.getX(), plot.getBottom());
    outPath.startNewSubPath(plot.getX(), plot.getBottom());

    for (int i = 0; i < n; ++i)
    {
        const auto& pt = history[static_cast<size_t>(i)];
        const float x = plot.getX() + static_cast<float>(i) * dx;

        const float inDb = static_cast<float>(nbundle::dsp::linToDb(std::max(1.0e-4f, pt.inPeak)));
        const float outDb = static_cast<float>(nbundle::dsp::linToDb(std::max(1.0e-4f, pt.outPeak)));
        const float inY = dbToY(inDb, plot);
        const float outY = dbToY(outDb, plot);

        inPath.lineTo(x, inY);
        outPath.lineTo(x, outY);

        // Envelope gain trace: map gainDb (-80..+18) relative to top/bottom of plot
        const float envNorm = std::clamp((pt.gainDb + 80.0f) / 98.0f, 0.0f, 1.0f);
        const float envY = plot.getBottom() - envNorm * plot.getHeight();
        if (i == 0)
            envPath.startNewSubPath(x, envY);
        else
            envPath.lineTo(x, envY);
    }

    inPath.lineTo(plot.getRight(), plot.getBottom());
    inPath.closeSubPath();
    outPath.lineTo(plot.getRight(), plot.getBottom());
    outPath.closeSubPath();

    // Input silhouette
    g.setColour(kTextMuted.withAlpha(0.18f));
    g.fillPath(inPath);
    g.setColour(kTextMuted.withAlpha(0.45f));
    g.strokePath(inPath, juce::PathStrokeType(1.0f));

    // Output silhouette
    g.setColour(modeColour.withAlpha(0.24f));
    g.fillPath(outPath);
    g.setColour(modeColour.withAlpha(0.85f));
    g.strokePath(outPath, juce::PathStrokeType(1.4f));

    // Gate envelope curve with tactile OLED glow
    drawGlowingPath(g, envPath, kCyan, 1.8f);

    // Threshold line (dashed)
    const float dashLengths[2] { 5.0f, 4.0f };
    juce::Path threshLine;
    threshLine.startNewSubPath(plot.getX(), threshY);
    threshLine.lineTo(plot.getRight(), threshY);
    juce::PathStrokeType stroke(1.5f);
    juce::Path dashedThresh;
    stroke.createDashedStroke(dashedThresh, threshLine, dashLengths, 2);
    g.setColour(kGoldBright);
    g.fillPath(dashedThresh);

    // Threshold label pill
    const juce::String thLabel = "THRESH " + nbundle::fmtDb(threshDb, false);
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    const int thW = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), thLabel) + 10;
    const float thLabelY = std::clamp(threshY - 17.0f, plot.getY() + 2.0f, plot.getBottom() - 18.0f);
    const auto thBox = juce::Rectangle<float>(plot.getRight() - static_cast<float>(thW) - 6.0f, thLabelY,
                                              static_cast<float>(thW), 15.0f);
    g.setColour(kBgObsidian.withAlpha(0.85f));
    g.fillRoundedRectangle(thBox, 3.0f);
    g.setColour(kGoldBright);
    g.drawText(thLabel, thBox, juce::Justification::centred);

    g.setColour(kCardBorder);
    g.drawRoundedRectangle(plot, 4.0f, 1.0f);
}

//==============================================================================
// NGateAudioProcessorEditor
//==============================================================================
NGateAudioProcessorEditor::NGateAudioProcessorEditor(NGateAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header Bar
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("solidOn", true);
    powerBtn.getProperties().set("accent", "eab354");
    addAndMakeVisible(powerBtn);
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NGate::params::kPower, powerBtn);

    prevPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        const int next = (processor.getCurrentProgram() - 1 + n) % n;
        processor.setCurrentProgram(next);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
    };
    addAndMakeVisible(prevPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    nextPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        const int next = (processor.getCurrentProgram() + 1) % n;
        processor.setCurrentProgram(next);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
    };
    addAndMakeVisible(nextPresetBtn);

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("accent", "eab354");
    slotBBtn.getProperties().set("accent", "eab354");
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

    scListenBtn.getProperties().set("accent", "42b8d4");
    extScBtn.getProperties().set("accent", "c78cff");
    deltaBtn.getProperties().set("accent", "e87b4a");
    addAndMakeVisible(scListenBtn);
    addAndMakeVisible(extScBtn);
    addAndMakeVisible(deltaBtn);
    scListenAtt = std::make_unique<ButtonAttachment>(apvts, NGate::params::kScListen, scListenBtn);
    extScAtt = std::make_unique<ButtonAttachment>(apvts, NGate::params::kExtSc, extScBtn);
    deltaAtt = std::make_unique<ButtonAttachment>(apvts, NGate::params::kDelta, deltaBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<GateOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: Gate Engine
    for (int i = 0; i < NGate::params::kModeCount; ++i)
    {
        auto& btn = modeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NGate::params::kModeNames[static_cast<size_t>(i)]);
        btn.getProperties().set("accent", i == NGate::params::kUpwardExp ? "42c288"
                                        : (i == NGate::params::kDuckGate ? "e87b4a"
                                        : (i == NGate::params::kExpander ? "4ea8e8" : "eab354")));
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NGate::params::kMode, static_cast<float>(i));
            const float curRange = nbundle::dsp::loadFloat(processor.getState(), NGate::params::kRange, -60.0f);
            if (i == NGate::params::kUpwardExp && curRange < 0.0f)
                nbundle::dsp::setParamPlain(processor.getState(), NGate::params::kRange, 12.0f);
            else if (i != NGate::params::kUpwardExp && curRange > 0.0f)
                nbundle::dsp::setParamPlain(processor.getState(), NGate::params::kRange, -60.0f);
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    // Card 1: Stereo Mode segmented buttons (LINKED | DUAL-MONO | M-S)
    for (int i = 0; i < NGate::params::kStereoModeCount; ++i)
    {
        auto& btn = stereoModeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NGate::params::kStereoModeNames[static_cast<size_t>(i)]);
        btn.getProperties().set("accent", "4ea8e8");
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NGate::params::kStereoMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    // Card 1: Trigger Mode segmented buttons (LEVEL | TRANSIENT)
    for (int i = 0; i < NGate::params::kTrigModeCount; ++i)
    {
        auto& btn = trigModeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NGate::params::kTrigModeNames[static_cast<size_t>(i)]);
        btn.getProperties().set("accent", i == NGate::params::kTrigTransient ? "f0a038" : "eab354");
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NGate::params::kTrigMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    auto setupKnob = [this](juce::Slider& s, const juce::String& accent, bool bipolar, double defVal)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        addAndMakeVisible(s);
    };

    setupKnob(thresholdSlider,  "eab354", false, -36.0);
    setupKnob(hysteresisSlider, "4ea8e8", false, 4.0);
    setupKnob(rangeSlider,      "e87b4a", true,  -60.0);
    setupKnob(ratioSlider,      "4ea8e8", false, 3.0);
    setupKnob(kneeSlider,       "42c288", false, 0.0);
    setupKnob(lookaheadSlider,  "42b8d4", false, 2.0);

    thresholdAtt  = std::make_unique<SliderAttachment>(apvts, NGate::params::kThreshold,  thresholdSlider);
    hysteresisAtt = std::make_unique<SliderAttachment>(apvts, NGate::params::kHysteresis, hysteresisSlider);
    rangeAtt      = std::make_unique<SliderAttachment>(apvts, NGate::params::kRange,      rangeSlider);
    ratioAtt      = std::make_unique<SliderAttachment>(apvts, NGate::params::kRatio,      ratioSlider);
    kneeAtt       = std::make_unique<SliderAttachment>(apvts, NGate::params::kKnee,       kneeSlider);
    lookaheadAtt  = std::make_unique<SliderAttachment>(apvts, NGate::params::kLookahead,  lookaheadSlider);

    // Card 2: Split-Band Gate, SC Slope & MIDI controls
    splitGateBtn.getProperties().set("accent", "c78cff");
    addAndMakeVisible(splitGateBtn);
    splitGateAtt = std::make_unique<ButtonAttachment>(apvts, NGate::params::kSplitGate, splitGateBtn);

    scSlopeBtn.getProperties().set("accent", "42b8d4");
    scSlopeBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NGate::params::kScSlope, 1);
        nbundle::dsp::setParamPlain(processor.getState(), NGate::params::kScSlope, cur == 0 ? 1.0f : 0.0f);
        refreshControlStates();
    };
    addAndMakeVisible(scSlopeBtn);

    midiTriggerBtn.getProperties().set("accent", "eab354");
    midiOutBtn.getProperties().set("accent", "42c288");
    addAndMakeVisible(midiTriggerBtn);
    addAndMakeVisible(midiOutBtn);
    midiTriggerAtt = std::make_unique<ButtonAttachment>(apvts, NGate::params::kMidiTrigger, midiTriggerBtn);
    midiOutAtt     = std::make_unique<ButtonAttachment>(apvts, NGate::params::kMidiOut,     midiOutBtn);

    for (int note = 0; note <= 127; ++note)
    {
        const auto noteName = juce::MidiMessage::getMidiNoteName(note, true, true, 3);
        midiNoteBox.addItem(noteName + " (" + juce::String(note) + ")", note + 1);
    }
    midiNoteBox.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(midiNoteBox);
    midiNoteAtt = std::make_unique<ComboBoxAttachment>(apvts, NGate::params::kMidiNote, midiNoteBox);

    // Card 2: Envelope & Sidechain
    setupKnob(attackSlider,  "eab354", false, 1.5);
    setupKnob(holdSlider,    "f0a038", false, 80.0);
    setupKnob(releaseSlider, "4ea8e8", false, 180.0);
    setupKnob(mixSlider,     "42c288", false, 100.0);
    setupKnob(scHpfSlider,     "42b8d4", false, 60.0);
    setupKnob(scLpfSlider,     "42b8d4", false, 16000.0);
    setupKnob(splitFreqSlider, "c78cff", false, 800.0);
    setupKnob(dynCloseSlider,  "e87b4a", false, 0.0);
    setupKnob(outputSlider,    "eab354", true,  0.0);

    attackAtt    = std::make_unique<SliderAttachment>(apvts, NGate::params::kAttack,    attackSlider);
    holdAtt      = std::make_unique<SliderAttachment>(apvts, NGate::params::kHold,      holdSlider);
    releaseAtt   = std::make_unique<SliderAttachment>(apvts, NGate::params::kRelease,   releaseSlider);
    mixAtt       = std::make_unique<SliderAttachment>(apvts, NGate::params::kMix,       mixSlider);
    scHpfAtt     = std::make_unique<SliderAttachment>(apvts, NGate::params::kScHpf,     scHpfSlider);
    scLpfAtt     = std::make_unique<SliderAttachment>(apvts, NGate::params::kScLpf,     scLpfSlider);
    splitFreqAtt = std::make_unique<SliderAttachment>(apvts, NGate::params::kSplitFreq, splitFreqSlider);
    dynCloseAtt  = std::make_unique<SliderAttachment>(apvts, NGate::params::kDynClose,  dynCloseSlider);
    outputAtt    = std::make_unique<SliderAttachment>(apvts, NGate::params::kOutput,    outputSlider);

    // Preset Browser
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nGate";
    adapter.filePatterns = "*.xml";
    adapter.listPresets = []() -> std::vector<nbundle::PresetEntry>
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < static_cast<int>(NGate::presets::kFactoryPresets.size()); ++i)
        {
            const auto& p = NGate::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = p.name;
            e.category = p.category;
            e.isUser = false;
            e.factoryIndex = i;
            entries.push_back(std::move(e));
        }

        const auto userDir = getUserPresetDir();
        if (userDir.isDirectory())
        {
            for (const auto& f : userDir.findChildFiles(juce::File::findFiles, true, "*.xml"))
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                e.name = f.getFileNameWithoutExtension();
                e.category = nbundle::PresetBrowser::kUserCategory;
                e.isUser = true;
                e.file = f;
                entries.push_back(std::move(e));
            }
        }
        return entries;
    };
    adapter.getCurrentKey = [this]() -> juce::String
    {
        if (currentUserPresetPath.isNotEmpty())
            return "user:" + currentUserPresetPath;
        return "factory:" + juce::String(processor.getCurrentProgram());
    };
    adapter.loadPreset = [this](const nbundle::PresetEntry& e, juce::String& statusOut) -> bool
    {
        if (!e.isUser && e.factoryIndex >= 0)
        {
            processor.setCurrentProgram(e.factoryIndex);
            currentUserPresetPath.clear();
            statusOut = "Loaded " + e.name;
            return true;
        }
        if (e.isUser && e.file.existsAsFile() && processor.loadPresetFromFile(e.file))
        {
            currentUserPresetPath = e.file.getFullPathName();
            statusOut = "Loaded " + e.name;
            return true;
        }
        statusOut = "Failed to load preset";
        return false;
    };
    adapter.onSaveAs = [this] { savePresetDialog(); };
    adapter.onInit = [this]
    {
        processor.initPreset();
        currentUserPresetPath.clear();
        updatePresetDisplay();
        if (presetBrowser) presetBrowser->refresh();
    };
    adapter.importPreset = [this](const juce::File& file, juce::String& statusOut) -> bool
    {
        if (!processor.loadPresetFromFile(file))
        {
            statusOut = "Invalid preset file.";
            return false;
        }
        auto target = file;
        const auto userDir = getUserPresetDir();
        if (!file.isAChildOf(userDir))
        {
            auto dest = userDir.getChildFile(file.getFileName());
            if (!dest.hasFileExtension(".xml"))
                dest = dest.withFileExtension(".xml");
            if (file.copyFileTo(dest))
                target = dest;
        }
        currentUserPresetPath = target.getFullPathName();
        statusOut = "Imported " + target.getFileNameWithoutExtension();
        updatePresetDisplay();
        refreshControlStates();
        return true;
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this]
    {
        updatePresetDisplay();
        refreshControlStates();
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    const float savedScale = nbundle::loadSavedUiScale("nGate", 1.0f);
    setSize(kBaseW, kBaseH);
    applyUiScale(nbundle::nearestScaleIndex(savedScale, kScales), false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NGateAudioProcessorEditor::~NGateAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NGateAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nGate")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NGateAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    setSize(kBaseW, kBaseH);
    if (persist)
        nbundle::saveUiScale("nGate", s);
}

void NGateAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nGate Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NGateAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis](const juce::FileChooser& fc)
        {
            if (safeThis == nullptr)
                return;
            auto file = fc.getResult();
            if (file != juce::File())
            {
                if (!file.hasFileExtension(".xml"))
                    file = file.withFileExtension(".xml");
                if (safeThis->processor.savePresetToFile(file))
                {
                    safeThis->currentUserPresetPath = file.getFullPathName();
                    safeThis->updatePresetDisplay();
                    if (safeThis->presetBrowser) safeThis->presetBrowser->refresh();
                }
            }
        });
}

void NGateAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NGateAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const int mode = nbundle::dsp::loadInt(apvts, NGate::params::kMode, 0);
    const int stereoMode = std::clamp(nbundle::dsp::loadInt(apvts, NGate::params::kStereoMode, 0), 0, NGate::params::kStereoModeCount - 1);
    const int trigMode = std::clamp(nbundle::dsp::loadInt(apvts, NGate::params::kTrigMode, 0), 0, NGate::params::kTrigModeCount - 1);
    const bool splitGateOn = nbundle::dsp::loadBool(apvts, NGate::params::kSplitGate, false);
    const int scSlope = std::clamp(nbundle::dsp::loadInt(apvts, NGate::params::kScSlope, 1), 0, 1);
    const bool midiOutOn = nbundle::dsp::loadBool(apvts, NGate::params::kMidiOut, false);

    for (int i = 0; i < NGate::params::kModeCount; ++i)
        modeBtns[static_cast<size_t>(i)].setToggleState(i == mode, juce::dontSendNotification);

    for (int i = 0; i < NGate::params::kStereoModeCount; ++i)
        stereoModeBtns[static_cast<size_t>(i)].setToggleState(i == stereoMode, juce::dontSendNotification);

    for (int i = 0; i < NGate::params::kTrigModeCount; ++i)
        trigModeBtns[static_cast<size_t>(i)].setToggleState(i == trigMode, juce::dontSendNotification);

    const bool isExpanderMode = (mode == NGate::params::kExpander || mode == NGate::params::kUpwardExp);
    ratioSlider.setEnabled(isExpanderMode);
    kneeSlider.setEnabled(isExpanderMode);
    splitFreqSlider.setEnabled(splitGateOn);

    scSlopeBtn.setButtonText(scSlope == 1 ? "24 dB" : "12 dB");
    scSlopeBtn.setToggleState(scSlope == 1, juce::dontSendNotification);
    midiNoteBox.setEnabled(midiOutOn);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NGateAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          currentMeters.grDb, true);
    refreshControlStates();

    const std::array<double, 16> curUiState {
        thresholdSlider.getValue(),
        hysteresisSlider.getValue(),
        rangeSlider.getValue(),
        ratioSlider.getValue(),
        kneeSlider.getValue(),
        lookaheadSlider.getValue(),
        attackSlider.getValue(),
        holdSlider.getValue(),
        releaseSlider.getValue(),
        mixSlider.getValue(),
        scHpfSlider.getValue(),
        scLpfSlider.getValue(),
        splitFreqSlider.getValue(),
        dynCloseSlider.getValue(),
        outputSlider.getValue(),
        static_cast<double>(nbundle::dsp::loadInt(processor.getState(), NGate::params::kMode, 0))
    };
    if (!uiStateInitialized || curUiState != lastUiState)
    {
        lastUiState = curUiState;
        uiStateInitialized = true;
        repaint(0, 276, kBaseW, kBaseH - 276);
    }
}

void NGateAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;

    g.fillAll(kBgObsidian);

    // Header bar
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(48, 0.0f, static_cast<float>(kBaseW));
    drawBrandBadge(g, { 12, 6, 122, 36 }, "nGate", "PRECISION GATE");

    // Cards
    nbundle::drawCard(g, { 12, 276, 446, 272 }, "GATE ENGINE", kGold);
    nbundle::drawCard(g, { 468, 276, 540, 272 }, "ENVELOPE & SIDECHAIN", kSky);

    // Trigger row label in Card 1
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("TRIGGER", 24, 335, 64, 20, juce::Justification::centredLeft);

    auto& apvts = processor.getState();
    const int mode = nbundle::dsp::loadInt(apvts, NGate::params::kMode, 0);
    const double rawRange = rangeSlider.getValue();
    const double dispRange = (mode == NGate::params::kUpwardExp)
                                 ? (rawRange >= 0.0 ? std::clamp(rawRange, 0.0, 18.0) : std::clamp(-rawRange, 0.0, 18.0))
                                 : std::clamp(rawRange, -80.0, 0.0);

    nbundle::drawKnobReadout(g, thresholdSlider,  "THRESHOLD",  nbundle::fmtDb(thresholdSlider.getValue(), false));
    nbundle::drawKnobReadout(g, hysteresisSlider, "HYSTERESIS", nbundle::fmtDb(hysteresisSlider.getValue(), false));
    nbundle::drawKnobReadout(g, rangeSlider,
                             mode == NGate::params::kUpwardExp ? "BOOST" : "RANGE",
                             nbundle::fmtDb(dispRange, mode == NGate::params::kUpwardExp));
    nbundle::drawKnobReadout(g, ratioSlider,      "RATIO",      juce::String(ratioSlider.getValue(), 1) + ":1");
    nbundle::drawKnobReadout(g, kneeSlider,       "KNEE",       nbundle::fmtDb(kneeSlider.getValue(), false));
    nbundle::drawKnobReadout(g, lookaheadSlider,  "LOOKAHEAD",  nbundle::fmtMs(lookaheadSlider.getValue()));

    const double hpfHz = scHpfSlider.getValue();
    const double lpfHz = scLpfSlider.getValue();
    nbundle::drawKnobReadout(g, attackSlider,  "ATTACK",  nbundle::fmtMs(attackSlider.getValue()));
    nbundle::drawKnobReadout(g, holdSlider,    "HOLD",    nbundle::fmtMs(holdSlider.getValue()));
    nbundle::drawKnobReadout(g, releaseSlider, "RELEASE", nbundle::fmtMs(releaseSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,     "MIX",     nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, scHpfSlider,     "SC HPF",     hpfHz <= 21.0 ? "OFF" : nbundle::fmtFreq(hpfHz));
    nbundle::drawKnobReadout(g, scLpfSlider,     "SC LPF",     lpfHz >= 19500.0 ? "OFF" : nbundle::fmtFreq(lpfHz));
    nbundle::drawKnobReadout(g, splitFreqSlider, "SPLIT FREQ", nbundle::fmtFreq(splitFreqSlider.getValue()));
    nbundle::drawKnobReadout(g, dynCloseSlider,  "DYN CLOSE",  nbundle::fmtPct(dynCloseSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider,    "OUTPUT",     nbundle::fmtDb(outputSlider.getValue(), true));
}

void NGateAudioProcessorEditor::resized()
{
    // Top bar (y=0..48)
    powerBtn.setBounds(140, 11, 28, 26);
    prevPresetBtn.setBounds(176, 11, 26, 26);
    presetDisplay.setBounds(204, 10, 248, 28);
    nextPresetBtn.setBounds(454, 11, 26, 26);
    savePresetBtn.setBounds(486, 11, 48, 26);

    slotABtn.setBounds(548, 11, 26, 26);
    copyABBtn.setBounds(576, 11, 22, 26);
    slotBBtn.setBounds(600, 11, 26, 26);
    undoBtn.setBounds(638, 11, 46, 26);
    redoBtn.setBounds(686, 11, 46, 26);

    scListenBtn.setBounds(742, 11, 74, 26);
    extScBtn.setBounds(820, 11, 60, 26);
    deltaBtn.setBounds(884, 11, 58, 26);
    scaleBtn.setBounds(954, 11, 54, 26);

    // Upper Deck (y=56..266)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 914, 210);
    meterBridge.setBounds(934, 56, 74, 210);

    // Card 1: Gate Engine (x=12..458, y=276..548)
    // Header right: Stereo Mode segmented buttons (LINKED | DUAL-MONO | M-S)
    stereoModeBtns[0].setBounds(246, 282, 60, 20);
    stereoModeBtns[1].setBounds(310, 282, 84, 20);
    stereoModeBtns[2].setBounds(398, 282, 48, 20);

    const int modeW = 98;
    const int modeGap = 6;
    for (int i = 0; i < NGate::params::kModeCount; ++i)
        modeBtns[static_cast<size_t>(i)].setBounds(24 + i * (modeW + modeGap), 308, modeW, 22);

    // Trigger Mode segmented buttons (LEVEL | TRANSIENT)
    trigModeBtns[0].setBounds(94, 335, 166, 20);
    trigModeBtns[1].setBounds(266, 335, 168, 20);

    const int c1Knob = 50;
    const int c1Row1Y = 380;
    const int c1Row2Y = 472;
    const int c1Step = 142;
    thresholdSlider.setBounds(68 + 0 * c1Step, c1Row1Y, c1Knob, c1Knob);
    hysteresisSlider.setBounds(68 + 1 * c1Step, c1Row1Y, c1Knob, c1Knob);
    rangeSlider.setBounds(68 + 2 * c1Step, c1Row1Y, c1Knob, c1Knob);

    ratioSlider.setBounds(68 + 0 * c1Step, c1Row2Y, c1Knob, c1Knob);
    kneeSlider.setBounds(68 + 1 * c1Step, c1Row2Y, c1Knob, c1Knob);
    lookaheadSlider.setBounds(68 + 2 * c1Step, c1Row2Y, c1Knob, c1Knob);

    // Card 2: Envelope & Sidechain (x=468..1008, y=276..548)
    // Header right: SPLIT, SC Slope, MIDI Trigger, MIDI Out, MIDI Note
    splitGateBtn.setBounds(668, 282, 54, 20);
    scSlopeBtn.setBounds(726, 282, 48, 20);
    midiTriggerBtn.setBounds(778, 282, 58, 20);
    midiOutBtn.setBounds(840, 282, 64, 20);
    midiNoteBox.setBounds(908, 282, 88, 20);

    const int c2Knob = 54;
    const int c2Row1Y = 328;
    const int c2Row2Y = 438;
    const int c2Step4 = 128;
    attackSlider.setBounds(498 + 0 * c2Step4, c2Row1Y, c2Knob, c2Knob);
    holdSlider.setBounds(498 + 1 * c2Step4, c2Row1Y, c2Knob, c2Knob);
    releaseSlider.setBounds(498 + 2 * c2Step4, c2Row1Y, c2Knob, c2Knob);
    mixSlider.setBounds(498 + 3 * c2Step4, c2Row1Y, c2Knob, c2Knob);

    const int c2Step5 = 104;
    scHpfSlider.setBounds(503 + 0 * c2Step5, c2Row2Y, c2Knob, c2Knob);
    scLpfSlider.setBounds(503 + 1 * c2Step5, c2Row2Y, c2Knob, c2Knob);
    splitFreqSlider.setBounds(503 + 2 * c2Step5, c2Row2Y, c2Knob, c2Knob);
    dynCloseSlider.setBounds(503 + 3 * c2Step5, c2Row2Y, c2Knob, c2Knob);
    outputSlider.setBounds(503 + 4 * c2Step5, c2Row2Y, c2Knob, c2Knob);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

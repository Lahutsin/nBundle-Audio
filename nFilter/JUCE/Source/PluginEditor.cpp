#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

//==============================================================================
// FilterOledDisplay
//==============================================================================
FilterOledDisplay::FilterOledDisplay(NFilterAudioProcessor& proc)
    : processor(proc)
{
}

void FilterOledDisplay::updateData(const NFilter::MeterSnapshot& meters)
{
    latestMeters = meters;
    repaint();
}

juce::Rectangle<float> FilterOledDisplay::getFreqPlotBox() const noexcept
{
    return { 12.0f, 28.0f, 676.0f, static_cast<float>(getHeight()) - 48.0f };
}

juce::Rectangle<float> FilterOledDisplay::getStepSeqBox() const noexcept
{
    return { 704.0f, 34.0f, static_cast<float>(getWidth()) - 716.0f, static_cast<float>(getHeight()) - 76.0f };
}

float FilterOledDisplay::freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept
{
    const float f = std::clamp(freqHz, 20.0f, 20000.0f);
    const float norm = (std::log10(f) - std::log10(20.0f)) / (std::log10(20000.0f) - std::log10(20.0f));
    return plot.getX() + norm * plot.getWidth();
}

float FilterOledDisplay::xToFreq(float x, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return std::pow(10.0f, std::log10(20.0f) + norm * (std::log10(20000.0f) - std::log10(20.0f)));
}

float FilterOledDisplay::dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept
{
    const float norm = std::clamp((db - minDb) / std::max(1.0f, maxDb - minDb), 0.0f, 1.0f);
    return plot.getBottom() - norm * plot.getHeight();
}

float FilterOledDisplay::yToRes(float y, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((plot.getBottom() - y) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);
    return norm * 100.0f;
}

float FilterOledDisplay::resToY(float resPct, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp(resPct / 100.0f, 0.0f, 1.0f);
    return plot.getBottom() - norm * plot.getHeight();
}

void FilterOledDisplay::setPadCutoffRes(juce::Point<float> pos)
{
    const auto plot = getFreqPlotBox();
    auto& st = processor.getState();
    nbundle::dsp::setParamPlain(st, NFilter::params::kCutoff, xToFreq(pos.x, plot));
    nbundle::dsp::setParamPlain(st, NFilter::params::kResonance, yToRes(pos.y, plot));
    repaint();
}

void FilterOledDisplay::handleStepDrag(juce::Point<float> pos)
{
    const auto box = getStepSeqBox();
    const int idx = std::clamp(static_cast<int>((pos.x - box.getX()) / std::max(1.0f, box.getWidth()) * 8.0f), 0, 7);
    const float val = std::clamp((box.getBottom() - pos.y) / std::max(1.0f, box.getHeight()), 0.0f, 1.0f);
    auto& st = processor.getState();
    if (activeStepDragIdx != idx)
    {
        if (activeStepDragIdx >= 0 && activeStepDragIdx < 8)
            if (auto* prev = st.getParameter(NFilter::params::kStepIds[static_cast<size_t>(activeStepDragIdx)]))
                prev->endChangeGesture();
        activeStepDragIdx = idx;
        if (auto* cur = st.getParameter(NFilter::params::kStepIds[static_cast<size_t>(activeStepDragIdx)]))
            cur->beginChangeGesture();
    }
    nbundle::dsp::setParamPlain(st, NFilter::params::kStepIds[static_cast<size_t>(idx)], val);
    repaint();
}

void FilterOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto pos = e.position;
    if (getFreqPlotBox().contains(pos))
    {
        dragMode = 1;
        auto& st = processor.getState();
        if (auto* p = st.getParameter(NFilter::params::kCutoff))    p->beginChangeGesture();
        if (auto* p = st.getParameter(NFilter::params::kResonance)) p->beginChangeGesture();
        setPadCutoffRes(pos);
    }
    else if (getStepSeqBox().expanded(4.0f, 6.0f).contains(pos))
    {
        dragMode = 2;
        handleStepDrag(pos);
    }
}

void FilterOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    const auto pos = e.position;
    if (dragMode == 1)
        setPadCutoffRes(pos);
    else if (dragMode == 2)
        handleStepDrag(pos);
}

void FilterOledDisplay::mouseUp(const juce::MouseEvent&)
{
    auto& st = processor.getState();
    if (dragMode == 1)
    {
        if (auto* p = st.getParameter(NFilter::params::kCutoff))    p->endChangeGesture();
        if (auto* p = st.getParameter(NFilter::params::kResonance)) p->endChangeGesture();
    }
    else if (dragMode == 2 && activeStepDragIdx >= 0 && activeStepDragIdx < 8)
    {
        if (auto* p = st.getParameter(NFilter::params::kStepIds[static_cast<size_t>(activeStepDragIdx)]))
            p->endChangeGesture();
        activeStepDragIdx = -1;
    }
    dragMode = 0;
    repaint();
}

void FilterOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const bool over = getFreqPlotBox().contains(e.position);
    if (over != hoverPlot)
    {
        hoverPlot = over;
        setMouseCursor(over ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void FilterOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (hoverPlot)
    {
        hoverPlot = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void FilterOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED well
    nbundle::theme::drawOledFrame(g, bounds, kGold, 7.0f);

    auto& apvts = processor.getState();
    const int mode        = std::clamp(nbundle::dsp::loadInt(apvts, NFilter::params::kFilterMode, 0), 0, NFilter::params::kFilterModeCount - 1);
    const int routing     = std::clamp(nbundle::dsp::loadInt(apvts, NFilter::params::kFilterRouting, 0), 0, NFilter::params::kFilterRoutingCount - 1);
    const int modeB       = std::clamp(nbundle::dsp::loadInt(apvts, NFilter::params::kFilterBMode, 2), 0, NFilter::params::kFilterModeCount - 1);
    const float bMorphSt  = nbundle::dsp::loadFloat(apvts, NFilter::params::kFilterBMorph, 0.0f);
    const float baseFc    = nbundle::dsp::loadFloat(apvts, NFilter::params::kCutoff, 1200.0f);
    const float resPct    = nbundle::dsp::loadFloat(apvts, NFilter::params::kResonance, 25.0f);
    const float modFcL    = std::clamp(latestMeters.modCutoffL, 20.0f, 20000.0f);
    const float modFcR    = std::clamp(latestMeters.modCutoffR, 20.0f, 20000.0f);
    const float modFcBL   = std::clamp(latestMeters.modCutoffBL, 20.0f, 20000.0f);
    const double sr       = std::max(8000.0, processor.getActiveSampleRate());
    const bool dualActive = (routing != 0);

    // Left: Frequency Response Plot
    const auto plot = getFreqPlotBox();
    constexpr float minDb = -36.0f;
    constexpr float maxDb = 24.0f;

    // Header inside OLED left
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    juce::String headerText = "FILTER A  //  " + juce::String(NFilter::params::kFilterModeNames[static_cast<size_t>(mode)]);
    if (mode == 6)
        headerText += " [" + juce::String(NFilter::Processor::getVowelLabel(modFcL)) + "]";
    if (dualActive)
    {
        const juce::String sep = (routing == 1) ? "  ->  " : "  ||  ";
        headerText = "DUAL (" + juce::String(NFilter::params::kFilterRoutingNames[static_cast<size_t>(routing)]) + ")  //  "
                   + juce::String(NFilter::params::kFilterModeShortNames[static_cast<size_t>(mode)]) + sep
                   + juce::String(NFilter::params::kFilterModeShortNames[static_cast<size_t>(modeB)]);
    }
    g.drawText(headerText, static_cast<int>(plot.getX()), 7, 360, 16, juce::Justification::centredLeft);

    const juce::String fcReadout = dualActive
        ? ("FC A: " + nbundle::fmtFreq(modFcL) + "   |   FC B: " + nbundle::fmtFreq(modFcBL) + " (" + (bMorphSt >= 0.0f ? "+" : "") + juce::String(bMorphSt, 1) + "st)")
        : ("FC L: " + nbundle::fmtFreq(modFcL) + "   |   FC R: " + nbundle::fmtFreq(modFcR));
    g.setColour(kGold);
    g.drawText(fcReadout, static_cast<int>(plot.getRight()) - 340, 7, 340, 16, juce::Justification::centredRight);

    // Grid lines
    constexpr std::array<float, 8> gridFreqs { 30.0f, 50.0f, 100.0f, 250.0f, 500.0f, 1000.0f, 5000.0f, 10000.0f };
    constexpr std::array<const char*, 8> gridLabels { "30", "50", "100", "250", "500", "1k", "5k", "10k" };

    g.setFont(juce::Font(juce::FontOptions(8.5f)));
    for (size_t i = 0; i < gridFreqs.size(); ++i)
    {
        const float gx = freqToX(gridFreqs[i], plot);
        g.setColour(kCardBorder.withAlpha(0.65f));
        g.drawVerticalLine(juce::roundToInt(gx), plot.getY(), plot.getBottom());
        g.setColour(kTextDim);
        g.drawText(gridLabels[i], juce::roundToInt(gx) - 16, juce::roundToInt(plot.getBottom()) + 2, 32, 12, juce::Justification::centred);
    }

    constexpr std::array<float, 5> gridDbs { 12.0f, 0.0f, -12.0f, -24.0f, -36.0f };
    for (float db : gridDbs)
    {
        const float gy = dbToY(db, plot, minDb, maxDb);
        g.setColour(db == 0.0f ? kBorderLight.withAlpha(0.75f) : kCardBorder.withAlpha(0.55f));
        g.drawHorizontalLine(juce::roundToInt(gy), plot.getX(), plot.getRight());
    }

    // Plot curves: Base (dim), Modulated R (Sky), Modulated L (Gold), Filter B (Cyan when Dual)
    constexpr int kNumPts = 160;
    juce::Path basePath, pathL, pathR, fillL, pathB, fillB;

    for (int i = 0; i < kNumPts; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(kNumPts - 1);
        const float freq = std::pow(10.0f, std::log10(20.0f) + norm * (std::log10(20000.0f) - std::log10(20.0f)));
        const float x = plot.getX() + norm * plot.getWidth();

        const float yBase = dbToY(static_cast<float>(NFilter::Processor::evaluateResponseDb(mode, freq, baseFc, resPct, sr)), plot, minDb, maxDb);
        const float yL    = dbToY(static_cast<float>(NFilter::Processor::evaluateResponseDb(mode, freq, modFcL, resPct, sr)), plot, minDb, maxDb);
        const float yR    = dbToY(static_cast<float>(NFilter::Processor::evaluateResponseDb(mode, freq, modFcR, resPct, sr)), plot, minDb, maxDb);
        const float yB    = dualActive
            ? dbToY(static_cast<float>(NFilter::Processor::evaluateResponseDb(modeB, freq, modFcBL, resPct, sr)), plot, minDb, maxDb)
            : plot.getBottom();

        if (i == 0)
        {
            basePath.startNewSubPath(x, yBase);
            pathL.startNewSubPath(x, yL);
            pathR.startNewSubPath(x, yR);
            fillL.startNewSubPath(x, plot.getBottom());
            fillL.lineTo(x, yL);
            if (dualActive)
            {
                pathB.startNewSubPath(x, yB);
                fillB.startNewSubPath(x, plot.getBottom());
                fillB.lineTo(x, yB);
            }
        }
        else
        {
            basePath.lineTo(x, yBase);
            pathL.lineTo(x, yL);
            pathR.lineTo(x, yR);
            fillL.lineTo(x, yL);
            if (dualActive)
            {
                pathB.lineTo(x, yB);
                fillB.lineTo(x, yB);
            }
        }
    }
    fillL.lineTo(plot.getRight(), plot.getBottom());
    fillL.closeSubPath();

    if (dualActive)
    {
        fillB.lineTo(plot.getRight(), plot.getBottom());
        fillB.closeSubPath();
        g.setColour(kCyan.withAlpha(0.10f));
        g.fillPath(fillB);
    }

    g.setColour(kGold.withAlpha(0.11f));
    g.fillPath(fillL);

    g.setColour(kTextDim.withAlpha(0.6f));
    g.strokePath(basePath, juce::PathStrokeType(1.0f));

    if (dualActive)
    {
        g.setColour(latestMeters.powerOn ? kCyan.withAlpha(0.92f) : kTextMuted);
        g.strokePath(pathB, juce::PathStrokeType(1.9f));

        const float markXB = freqToX(modFcBL, plot);
        const float markYB = dbToY(static_cast<float>(NFilter::Processor::evaluateResponseDb(modeB, modFcBL, modFcBL, resPct, sr)), plot, minDb, maxDb);
        g.setColour(kCyan.withAlpha(0.45f));
        g.drawVerticalLine(juce::roundToInt(markXB), plot.getY(), plot.getBottom());
        g.setColour(kCyan);
        g.fillEllipse(markXB - 4.0f, markYB - 4.0f, 8.0f, 8.0f);
    }

    if (std::abs(modFcR - modFcL) > 2.0f)
    {
        g.setColour(kSky.withAlpha(0.85f));
        g.strokePath(pathR, juce::PathStrokeType(1.6f));
    }

    g.setColour(latestMeters.powerOn ? kGold : kTextMuted);
    g.strokePath(pathL, juce::PathStrokeType(2.2f));

    // Real-time modulated cutoff markers (L and R)
    const float markXR = freqToX(modFcR, plot);
    const float markYR = dbToY(static_cast<float>(NFilter::Processor::evaluateResponseDb(mode, modFcR, modFcR, resPct, sr)), plot, minDb, maxDb);
    if (std::abs(modFcR - modFcL) > 2.0f)
    {
        g.setColour(kSky.withAlpha(0.55f));
        g.drawVerticalLine(juce::roundToInt(markXR), plot.getY(), plot.getBottom());
        g.setColour(kSky);
        g.fillEllipse(markXR - 4.0f, markYR - 4.0f, 8.0f, 8.0f);
    }

    const float markXL = freqToX(modFcL, plot);
    const float markYL = dbToY(static_cast<float>(NFilter::Processor::evaluateResponseDb(mode, modFcL, modFcL, resPct, sr)), plot, minDb, maxDb);
    g.setColour(kGold.withAlpha(0.65f));
    g.drawVerticalLine(juce::roundToInt(markXL), plot.getY(), plot.getBottom());
    g.setColour(kGoldBright);
    g.fillEllipse(markXL - 4.5f, markYL - 4.5f, 9.0f, 9.0f);

    // Interactive XY Filter Pad node (Base Cutoff X, Resonance Y)
    {
        const float padX = freqToX(baseFc, plot);
        const float padY = resToY(resPct, plot);
        const float alpha = (dragMode == 1) ? 0.90f : (hoverPlot ? 0.65f : 0.38f);
        g.setColour(kTextMain.withAlpha(alpha * 0.45f));
        g.drawHorizontalLine(juce::roundToInt(padY), plot.getX(), plot.getRight());
        g.drawVerticalLine(juce::roundToInt(padX), plot.getY(), plot.getBottom());
        g.setColour(kGoldBright.withAlpha(alpha));
        g.drawEllipse(padX - 6.5f, padY - 6.5f, 13.0f, 13.0f, 1.4f);
        g.fillEllipse(padX - 2.0f, padY - 2.0f, 4.0f, 4.0f);

        if (dragMode == 1 || hoverPlot)
        {
            const juce::String xyTxt = "XY PAD  " + nbundle::fmtFreq(baseFc) + " / " + nbundle::fmtPct(resPct);
            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            g.setColour(kGoldBright);
            g.drawText(xyTxt, static_cast<int>(plot.getX()) + 6, static_cast<int>(plot.getY()) + 4, 180, 14, juce::Justification::centredLeft);
        }
    }

    // Vertical divider
    g.setColour(kCardBorder);
    g.drawVerticalLine(696, 10.0f, bounds.getBottom() - 10.0f);

    // Right: 8-Step Sequencer Overlay + Mod Telemetry
    const auto seqBox = getStepSeqBox();
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("8-STEP SEQUENCER", static_cast<int>(seqBox.getX()), 7, 170, 16, juce::Justification::centredLeft);

    const int stepLen    = std::clamp(nbundle::dsp::loadInt(apvts, NFilter::params::kStepLength, 8), 2, 8);
    const int activeStep = std::clamp(latestMeters.stepIndex, 0, stepLen - 1);
    g.setColour(kModAccent);
    g.drawText("STEP " + juce::String(activeStep + 1) + "/" + juce::String(stepLen),
               static_cast<int>(seqBox.getRight()) - 90, 7, 90, 16, juce::Justification::centredRight);

    const float barSlotW = seqBox.getWidth() / 8.0f;
    for (int s = 0; s < 8; ++s)
    {
        const bool inRange = (s < stepLen);
        const float level = std::clamp(nbundle::dsp::loadFloat(apvts, NFilter::params::kStepIds[static_cast<size_t>(s)], 0.5f), 0.0f, 1.0f);
        const auto slot = juce::Rectangle<float>(seqBox.getX() + s * barSlotW + 3.0f, seqBox.getY(), barSlotW - 6.0f, seqBox.getHeight());
        g.setColour(inRange ? kCtrlBg : kCtrlBg.withAlpha(0.45f));
        g.fillRoundedRectangle(slot, 3.0f);

        const float fillH = std::max(3.0f, slot.getHeight() * level);
        const auto fillRect = juce::Rectangle<float>(slot.getX(), slot.getBottom() - fillH, slot.getWidth(), fillH);
        const bool isActive = (s == activeStep);
        g.setColour(isActive ? kGoldBright : (inRange ? kModAccent.withAlpha(0.72f) : kTextDim.withAlpha(0.25f)));
        g.fillRoundedRectangle(fillRect, 3.0f);

        if (isActive)
        {
            g.setColour(kGoldBright);
            g.drawRoundedRectangle(slot.reduced(0.5f), 3.0f, 1.2f);
        }
    }

    // Bottom telemetry strip under step sequencer
    const float teleY = seqBox.getBottom() + 8.0f;
    const float meterW = (seqBox.getWidth() - 16.0f) / 3.0f;
    auto drawMiniMod = [&](int idx, const juce::String& name, float norm01, juce::Colour col)
    {
        const float mx = seqBox.getX() + idx * (meterW + 8.0f);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(name, juce::roundToInt(mx), juce::roundToInt(teleY), juce::roundToInt(meterW), 12, juce::Justification::centredLeft);

        const auto barBg = juce::Rectangle<float>(mx, teleY + 14.0f, meterW, 6.0f);
        g.setColour(kCtrlBg);
        g.fillRoundedRectangle(barBg, 3.0f);
        g.setColour(col);
        g.fillRoundedRectangle(barBg.withWidth(std::max(2.0f, barBg.getWidth() * std::clamp(norm01, 0.0f, 1.0f))), 3.0f);
    };

    const bool midiEnvOn = nbundle::dsp::loadBool(apvts, NFilter::params::kMidiEnv, false);
    drawMiniMod(0, "LFO",  0.5f + 0.5f * latestMeters.lfoValue, kGold);
    drawMiniMod(1, midiEnvOn ? "M-ENV" : "ENV", latestMeters.envValue, midiEnvOn ? kModAccent : kAmber);
    drawMiniMod(2, "STEP", latestMeters.stepValue,              kModAccent);
}

//==============================================================================
// NFilterAudioProcessorEditor
//==============================================================================
NFilterAudioProcessorEditor::NFilterAudioProcessorEditor(NFilterAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header controls
    powerBtn.setButtonText("PWR");
    powerBtn.getProperties().set("accent", "42c288");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NFilter::params::kPower, powerBtn);
    addAndMakeVisible(powerBtn);

    prevPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() - 1 + n) % n);
            currentUserPresetPath.clear();
            updatePresetDisplay();
            refreshControlStates();
        }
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
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() + 1) % n);
            currentUserPresetPath.clear();
            updatePresetDisplay();
            refreshControlStates();
        }
    };
    addAndMakeVisible(nextPresetBtn);

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true);  refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    mixLockBtn.getProperties().set("accent", "eab354");
    mixLockAtt = std::make_unique<ButtonAttachment>(apvts, NFilter::params::kMixLock, mixLockBtn);
    addAndMakeVisible(mixLockBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<FilterOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    auto initKnob = [this](juce::Slider& s, const juce::String& accent, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        s.onValueChange = [this] { repaint(12, 266, 1116, 322); };
        addAndMakeVisible(s);
    };

    // Card 1: Filter Core
    for (int i = 0; i < NFilter::params::kFilterModeCount; ++i)
    {
        auto& b = filterModeBtns[static_cast<size_t>(i)];
        b.setButtonText(NFilter::params::kFilterModeShortNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NFilter::params::kFilterMode, static_cast<float>(i));
        };
        addAndMakeVisible(b);
    }

    for (int i = 0; i < NFilter::params::kFilterRoutingCount; ++i)
    {
        auto& b = filterRoutingBtns[static_cast<size_t>(i)];
        b.setButtonText(NFilter::params::kFilterRoutingNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "42b8d4");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NFilter::params::kFilterRouting, static_cast<float>(i));
        };
        addAndMakeVisible(b);
    }

    for (int i = 0; i < NFilter::params::kDrivePosCount; ++i)
    {
        auto& b = drivePosBtns[static_cast<size_t>(i)];
        b.setButtonText(NFilter::params::kDrivePosNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "e87b4a");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NFilter::params::kDrivePos, static_cast<float>(i));
        };
        addAndMakeVisible(b);
    }

    for (int i = 0; i < NFilter::params::kFilterModeCount; ++i)
        filterBModeBox.addItem("B: " + juce::String(NFilter::params::kFilterBModeNames[static_cast<size_t>(i)]), i + 1);
    filterBModeAtt = std::make_unique<ComboAttachment>(apvts, NFilter::params::kFilterBMode, filterBModeBox);
    addAndMakeVisible(filterBModeBox);

    initKnob(cutoffSlider,       "eab354", 1200.0);
    initKnob(resonanceSlider,    "eab354", 25.0);
    initKnob(driveSlider,        "e87b4a", 12.0);
    initKnob(filterBMorphSlider, "42b8d4", 0.0, true);
    initKnob(spreadSlider,       "4ea8e8", 0.0, true);
    initKnob(mixSlider,          "42c288", 100.0);
    initKnob(outputSlider,       "eab354", 0.0, true);
    initKnob(midiTrackSlider,    "c78cff", 0.0);
    initKnob(midiVelSlider,      "c78cff", 0.0);

    cutoffAtt       = std::make_unique<SliderAttachment>(apvts, NFilter::params::kCutoff, cutoffSlider);
    resonanceAtt    = std::make_unique<SliderAttachment>(apvts, NFilter::params::kResonance, resonanceSlider);
    driveAtt        = std::make_unique<SliderAttachment>(apvts, NFilter::params::kDrive, driveSlider);
    filterBMorphAtt = std::make_unique<SliderAttachment>(apvts, NFilter::params::kFilterBMorph, filterBMorphSlider);
    spreadAtt       = std::make_unique<SliderAttachment>(apvts, NFilter::params::kSpread, spreadSlider);
    mixAtt          = std::make_unique<SliderAttachment>(apvts, NFilter::params::kMix, mixSlider);
    outputAtt       = std::make_unique<SliderAttachment>(apvts, NFilter::params::kOutput, outputSlider);
    midiTrackAtt    = std::make_unique<SliderAttachment>(apvts, NFilter::params::kMidiTrack, midiTrackSlider);
    midiVelAtt      = std::make_unique<SliderAttachment>(apvts, NFilter::params::kMidiVel, midiVelSlider);

    // Card 2: Modulation Matrix
    for (int i = 0; i < NFilter::params::kLfoShapeCount; ++i)
    {
        auto& b = lfoShapeBtns[static_cast<size_t>(i)];
        b.setButtonText(NFilter::params::kLfoShapeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "c78cff");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NFilter::params::kLfoShape, static_cast<float>(i));
        };
        addAndMakeVisible(b);
    }

    lfoSyncBtn.getProperties().set("accent", "c78cff");
    lfoSyncAtt = std::make_unique<ButtonAttachment>(apvts, NFilter::params::kLfoSync, lfoSyncBtn);
    addAndMakeVisible(lfoSyncBtn);

    for (int i = 0; i < static_cast<int>(nbundle::dsp::kSyncDivNames.size()); ++i)
        lfoSyncDivBox.addItem(nbundle::dsp::kSyncDivNames[static_cast<size_t>(i)], i + 1);
    lfoSyncDivAtt = std::make_unique<ComboAttachment>(apvts, NFilter::params::kLfoSyncDiv, lfoSyncDivBox);
    addAndMakeVisible(lfoSyncDivBox);

    initKnob(lfoRateSlider,   "c78cff", 1.2);
    initKnob(lfoDepthSlider,  "c78cff", 30.0, true);
    initKnob(lfoStereoSlider, "4ea8e8", 0.0);

    lfoRateAtt   = std::make_unique<SliderAttachment>(apvts, NFilter::params::kLfoRate, lfoRateSlider);
    lfoDepthAtt  = std::make_unique<SliderAttachment>(apvts, NFilter::params::kLfoDepth, lfoDepthSlider);
    lfoStereoAtt = std::make_unique<SliderAttachment>(apvts, NFilter::params::kLfoStereo, lfoStereoSlider);

    initKnob(envDepthSlider,   "f0a038", 0.0, true);
    initKnob(envAttackSlider,  "f0a038", 10.0);
    initKnob(envReleaseSlider, "f0a038", 150.0);

    envDepthAtt   = std::make_unique<SliderAttachment>(apvts, NFilter::params::kEnvDepth, envDepthSlider);
    envAttackAtt  = std::make_unique<SliderAttachment>(apvts, NFilter::params::kEnvAttack, envAttackSlider);
    envReleaseAtt = std::make_unique<SliderAttachment>(apvts, NFilter::params::kEnvRelease, envReleaseSlider);

    stepSyncBtn.getProperties().set("accent", "42b8d4");
    stepSyncAtt = std::make_unique<ButtonAttachment>(apvts, NFilter::params::kStepSync, stepSyncBtn);
    addAndMakeVisible(stepSyncBtn);

    for (int i = 0; i < static_cast<int>(nbundle::dsp::kSyncDivNames.size()); ++i)
        stepSyncDivBox.addItem(nbundle::dsp::kSyncDivNames[static_cast<size_t>(i)], i + 1);
    stepSyncDivAtt = std::make_unique<ComboAttachment>(apvts, NFilter::params::kStepSyncDiv, stepSyncDivBox);
    addAndMakeVisible(stepSyncDivBox);

    for (int len = 2; len <= 8; ++len)
        stepLengthBox.addItem("STEP LEN: " + juce::String(len), len);
    stepLengthBox.onChange = [this]
    {
        const int id = stepLengthBox.getSelectedId();
        if (id >= 2 && id <= 8)
            nbundle::dsp::setParamPlain(processor.getState(), NFilter::params::kStepLength, static_cast<float>(id));
    };
    addAndMakeVisible(stepLengthBox);

    initKnob(stepRateSlider,   "42b8d4", 4.0);
    initKnob(stepDepthSlider,  "42b8d4", 0.0, true);
    initKnob(stepSmoothSlider, "42b8d4", 10.0);

    stepRateAtt   = std::make_unique<SliderAttachment>(apvts, NFilter::params::kStepRate, stepRateSlider);
    stepDepthAtt  = std::make_unique<SliderAttachment>(apvts, NFilter::params::kStepDepth, stepDepthSlider);
    stepSmoothAtt = std::make_unique<SliderAttachment>(apvts, NFilter::params::kStepSmooth, stepSmoothSlider);

    trigResetBtn.getProperties().set("accent", "f0a038");
    trigResetAtt = std::make_unique<ButtonAttachment>(apvts, NFilter::params::kTrigReset, trigResetBtn);
    addAndMakeVisible(trigResetBtn);

    initKnob(trigThreshSlider, "f0a038", -18.0);
    trigThreshAtt = std::make_unique<SliderAttachment>(apvts, NFilter::params::kTrigThresh, trigThreshSlider);

    extScBtn.getProperties().set("accent", "f0a038");
    extScAtt = std::make_unique<ButtonAttachment>(apvts, NFilter::params::kExtSc, extScBtn);
    addAndMakeVisible(extScBtn);

    midiRetrigBtn.getProperties().set("accent", "c78cff");
    midiRetrigAtt = std::make_unique<ButtonAttachment>(apvts, NFilter::params::kMidiRetrig, midiRetrigBtn);
    addAndMakeVisible(midiRetrigBtn);

    midiEnvBtn.getProperties().set("accent", "c78cff");
    midiEnvAtt = std::make_unique<ButtonAttachment>(apvts, NFilter::params::kMidiEnv, midiEnvBtn);
    addAndMakeVisible(midiEnvBtn);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nFilter";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& pr = NFilter::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = pr.name;
            e.category = pr.category;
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
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this]
    {
        updatePresetDisplay();
        refreshControlStates();
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    const float savedScale = nbundle::loadSavedUiScale("nFilter", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseW, kBaseH);
    applyUiScale(scaleIndex, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NFilterAudioProcessorEditor::~NFilterAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NFilterAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nFilter")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NFilterAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    if (persist)
        nbundle::saveUiScale("nFilter", s);
}

void NFilterAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nFilter Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NFilterAudioProcessorEditor> safeThis(this);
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

void NFilterAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NFilterAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const int filterMode    = nbundle::dsp::loadInt(apvts, NFilter::params::kFilterMode, 0);
    const int filterRouting = nbundle::dsp::loadInt(apvts, NFilter::params::kFilterRouting, 0);
    const int drivePos      = nbundle::dsp::loadInt(apvts, NFilter::params::kDrivePos, 0);
    const int lfoShape      = nbundle::dsp::loadInt(apvts, NFilter::params::kLfoShape, 0);
    const bool lfoSync      = nbundle::dsp::loadBool(apvts, NFilter::params::kLfoSync, false);
    const bool stepSync     = nbundle::dsp::loadBool(apvts, NFilter::params::kStepSync, true);
    const int  stepLen      = std::clamp(nbundle::dsp::loadInt(apvts, NFilter::params::kStepLength, 8), 2, 8);
    const bool trigReset    = nbundle::dsp::loadBool(apvts, NFilter::params::kTrigReset, false);

    for (int i = 0; i < NFilter::params::kFilterModeCount; ++i)
        filterModeBtns[static_cast<size_t>(i)].setToggleState(i == filterMode, juce::dontSendNotification);

    for (int i = 0; i < NFilter::params::kFilterRoutingCount; ++i)
        filterRoutingBtns[static_cast<size_t>(i)].setToggleState(i == filterRouting, juce::dontSendNotification);

    for (int i = 0; i < NFilter::params::kDrivePosCount; ++i)
        drivePosBtns[static_cast<size_t>(i)].setToggleState(i == drivePos, juce::dontSendNotification);

    const bool dualActive = (filterRouting != 0);
    filterBModeBox.setEnabled(dualActive);
    filterBMorphSlider.setEnabled(dualActive);

    for (int i = 0; i < NFilter::params::kLfoShapeCount; ++i)
        lfoShapeBtns[static_cast<size_t>(i)].setToggleState(i == lfoShape, juce::dontSendNotification);

    lfoRateSlider.setEnabled(!lfoSync);
    lfoSyncDivBox.setEnabled(lfoSync);
    stepRateSlider.setEnabled(!stepSync);
    stepSyncDivBox.setEnabled(stepSync);
    if (stepLengthBox.getSelectedId() != stepLen)
        stepLengthBox.setSelectedId(stepLen, juce::dontSendNotification);
    trigThreshSlider.setEnabled(trigReset);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NFilterAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          0.0f, false);
    refreshControlStates();

    const double bpmNow = std::round(processor.getLastHostBpm());
    const float fcNow = std::round(currentMeters.modCutoffL);
    if (bpmNow != lastShownBpm || fcNow != lastShownFc)
    {
        lastShownBpm = bpmNow;
        lastShownFc = fcNow;
        repaint(860, 11, 206, 26);
    }
    if (currentMeters.trigActive != lastShownTrig)
    {
        lastShownTrig = currentMeters.trigActive;
        repaint(800, 327, 16, 16);
    }
}

void NFilterAudioProcessorEditor::resized()
{
    // Top Header Bar (y=0..48)
    powerBtn.setBounds(142, 11, 34, 26);
    prevPresetBtn.setBounds(184, 11, 26, 26);
    presetDisplay.setBounds(212, 10, 266, 28);
    nextPresetBtn.setBounds(480, 11, 26, 26);
    savePresetBtn.setBounds(512, 11, 48, 26);

    slotABtn.setBounds(574, 11, 26, 26);
    copyABBtn.setBounds(602, 11, 22, 26);
    slotBBtn.setBounds(626, 11, 26, 26);
    undoBtn.setBounds(664, 11, 46, 26);
    redoBtn.setBounds(712, 11, 46, 26);
    mixLockBtn.setBounds(772, 11, 76, 26);

    scaleBtn.setBounds(1076, 11, 52, 26);

    // Upper Deck (y=56..256)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 1030, 200);
    meterBridge.setBounds(1050, 56, 78, 200);

    // Card 1: Filter Core (x=12..522, y=266..588, w=510)
    // Row 0: LP 24, LP 12, HP 24, BP 12 (4 x 68px, gap 5px -> right edge 311)
    for (int i = 0; i < 4; ++i)
        filterModeBtns[static_cast<size_t>(i)].setBounds(24 + i * 73, 298, 68, 22);
    // Row 1: NOTCH, COMB, FORMANT (3 x 92px, gap 6px -> right edge 312)
    for (int i = 4; i < NFilter::params::kFilterModeCount; ++i)
        filterModeBtns[static_cast<size_t>(i)].setBounds(24 + (i - 4) * 98, 324, 92, 22);

    for (int i = 0; i < NFilter::params::kFilterRoutingCount; ++i)
        filterRoutingBtns[static_cast<size_t>(i)].setBounds(326 + i * 62, 298, 58, 22);

    filterBModeBox.setBounds(326, 324, 182, 22);

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size = 48)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    const int filterCx[4] = { 76, 198, 320, 442 };
    placeKnob(cutoffSlider,       filterCx[0], 372, 48);
    placeKnob(resonanceSlider,    filterCx[1], 372, 48);
    placeKnob(driveSlider,        filterCx[2], 372, 48);
    placeKnob(filterBMorphSlider, filterCx[3], 372, 48);

    const int filterRow2Cx[5] = { 64, 165, 266, 367, 468 };
    placeKnob(spreadSlider,       filterRow2Cx[0], 474, 48);
    placeKnob(mixSlider,          filterRow2Cx[1], 474, 48);
    placeKnob(outputSlider,       filterRow2Cx[2], 474, 48);
    placeKnob(midiTrackSlider,    filterRow2Cx[3], 474, 48);
    placeKnob(midiVelSlider,      filterRow2Cx[4], 474, 48);

    for (int i = 0; i < NFilter::params::kDrivePosCount; ++i)
        drivePosBtns[static_cast<size_t>(i)].setBounds(192 + i * 66, 554, 60, 20);

    // Card 2: Modulation Matrix (x=532..1128, y=266..588, w=596)
    for (int i = 0; i < NFilter::params::kLfoShapeCount; ++i)
        lfoShapeBtns[static_cast<size_t>(i)].setBounds(546 + i * 54, 298, 50, 22);

    extScBtn.setBounds(822, 298, 56, 22);
    midiRetrigBtn.setBounds(882, 298, 54, 22);
    midiEnvBtn.setBounds(822, 324, 114, 22);

    lfoSyncBtn.setBounds(546, 324, 76, 22);
    lfoSyncDivBox.setBounds(628, 324, 76, 22);
    trigResetBtn.setBounds(716, 324, 82, 22);

    stepSyncBtn.setBounds(944, 298, 84, 22);
    stepSyncDivBox.setBounds(1034, 298, 82, 22);
    stepLengthBox.setBounds(944, 324, 172, 22);

    const int modCx[5] = { 592, 711, 830, 949, 1068 };
    placeKnob(lfoRateSlider,   modCx[0], 376, 48);
    placeKnob(lfoDepthSlider,  modCx[1], 376, 48);
    placeKnob(lfoStereoSlider, modCx[2], 376, 48);
    placeKnob(trigThreshSlider,modCx[3], 376, 48);
    placeKnob(stepDepthSlider, modCx[4], 376, 48);

    placeKnob(envDepthSlider,   modCx[0], 488, 48);
    placeKnob(envAttackSlider,  modCx[1], 488, 48);
    placeKnob(envReleaseSlider, modCx[2], 488, 48);
    placeKnob(stepSmoothSlider, modCx[3], 488, 48);
    placeKnob(stepRateSlider,   modCx[4], 488, 48);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NFilterAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header bar
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 12, 4, 124, 40 }, "nFilter", "MODULATED FILTER");

    // Header telemetry pill
    {
        const juce::Rectangle<int> pill(860, 11, 206, 26);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(pill.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(pill.toFloat().reduced(0.5f), 5.0f, 1.0f);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        const juce::String msg = "BPM: " + juce::String(processor.getLastHostBpm(), 0)
                               + "   |   FC: " + nbundle::fmtFreq(currentMeters.modCutoffL);
        g.drawFittedText(msg, pill.reduced(8, 2), juce::Justification::centred, 1);
    }

    // Cards
    nbundle::drawCard(g, { 12,  266, 510, 322 }, "FILTER CORE",       kGold);
    nbundle::drawCard(g, { 532, 266, 596, 322 }, "MODULATION MATRIX", kModAccent);

    // Card 1 knob readouts
    const double bMorphVal = filterBMorphSlider.getValue();
    const juce::String bMorphStr = (bMorphVal >= 0.05 ? "+" : "") + juce::String(bMorphVal, 1) + " st";
    nbundle::drawKnobReadout(g, cutoffSlider,       "CUTOFF",    nbundle::fmtFreq(cutoffSlider.getValue()));
    nbundle::drawKnobReadout(g, resonanceSlider,    "RESONANCE", nbundle::fmtPct(resonanceSlider.getValue()));
    nbundle::drawKnobReadout(g, driveSlider,        "DRIVE",     nbundle::fmtPct(driveSlider.getValue()));
    nbundle::drawKnobReadout(g, filterBMorphSlider, "B MORPH",   bMorphStr);
    nbundle::drawKnobReadout(g, spreadSlider,       "SPREAD",    nbundle::fmtPct(spreadSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,          "MIX",       nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider,       "OUTPUT",    nbundle::fmtDb(outputSlider.getValue()));
    nbundle::drawKnobReadout(g, midiTrackSlider,    "KEY TRK",   nbundle::fmtPct(midiTrackSlider.getValue()));
    nbundle::drawKnobReadout(g, midiVelSlider,      "VEL",       nbundle::fmtPct(midiVelSlider.getValue()));

    // Drive Routing label
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("DRIVE STAGE", 94, 554, 90, 20, juce::Justification::centredRight);

    // Card 2 knob readouts
    const bool lfoSyncOn = lfoSyncBtn.getToggleState();
    const juce::String lfoRateText = lfoSyncOn
        ? juce::String(nbundle::dsp::kSyncDivNames[static_cast<size_t>(std::clamp(lfoSyncDivBox.getSelectedItemIndex(), 0, 11))])
        : (juce::String(lfoRateSlider.getValue(), 2) + " Hz");

    const bool stepSyncOn = stepSyncBtn.getToggleState();
    const juce::String stepRateText = stepSyncOn
        ? juce::String(nbundle::dsp::kSyncDivNames[static_cast<size_t>(std::clamp(stepSyncDivBox.getSelectedItemIndex(), 0, 11))])
        : (juce::String(stepRateSlider.getValue(), 2) + " Hz");

    nbundle::drawKnobReadout(g, lfoRateSlider,    "LFO RATE",  lfoRateText);
    nbundle::drawKnobReadout(g, lfoDepthSlider,   "LFO DEPTH", nbundle::fmtPct(lfoDepthSlider.getValue()));
    nbundle::drawKnobReadout(g, lfoStereoSlider,  "STEREO PH", juce::String(lfoStereoSlider.getValue(), 0) + juce::String::fromUTF8("\xc2\xb0"));
    nbundle::drawKnobReadout(g, trigThreshSlider, "TRIG THRS", nbundle::fmtDb(trigThreshSlider.getValue(), false));
    nbundle::drawKnobReadout(g, stepDepthSlider,  "STEP DEPTH",nbundle::fmtPct(stepDepthSlider.getValue()));

    nbundle::drawKnobReadout(g, envDepthSlider,   "ENV DEPTH", nbundle::fmtPct(envDepthSlider.getValue()));
    nbundle::drawKnobReadout(g, envAttackSlider,  "ENV ATK",   nbundle::fmtMs(envAttackSlider.getValue()));
    nbundle::drawKnobReadout(g, envReleaseSlider, "ENV REL",   nbundle::fmtMs(envReleaseSlider.getValue()));
    nbundle::drawKnobReadout(g, stepSmoothSlider, "STEP GLIDE",nbundle::fmtPct(stepSmoothSlider.getValue()));
    nbundle::drawKnobReadout(g, stepRateSlider,   "STEP RATE", stepRateText);

    // Subtle trigger LED indicator next to TRIG RST button
    {
        const auto ledBounds = juce::Rectangle<float>(804.0f, 331.0f, 8.0f, 8.0f);
        g.setColour(currentMeters.trigActive ? kAmber : kCtrlBg);
        g.fillEllipse(ledBounds);
        g.setColour(currentMeters.trigActive ? kGoldBright : kCardBorder);
        g.drawEllipse(ledBounds, 1.0f);
    }
}

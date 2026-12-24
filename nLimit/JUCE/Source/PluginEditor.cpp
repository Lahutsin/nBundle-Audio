#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 980;
constexpr int kBaseHeight = 560;
constexpr std::array<float, 4> kScaleFactors { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

void setParamNormalized(juce::AudioProcessorValueTreeState& state, const juce::String& id, float plainVal)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(plainVal));
}

float getParamPlain(juce::AudioProcessorValueTreeState& state, const char* id, float defVal = 0.0f)
{
    if (auto* v = state.getRawParameterValue(id))
        return v->load(std::memory_order_relaxed);
    return defVal;
}

juce::String fmtLufs(float v)
{
    if (v <= -69.5f) return "-inf";
    return juce::String(v, 1);
}

juce::String fmtPeak(float v)
{
    if (v <= -59.5f) return "-inf";
    return juce::String(v, 1);
}
} // namespace

// ============================================================================
// Recessed OLED Waveform, Gain Reduction & LUFS Telemetry Display
// ============================================================================
LimiterOledDisplay::LimiterOledDisplay(NLimitAudioProcessor& proc) : processor(proc)
{
    history.fill({});
}

void LimiterOledDisplay::updateData(const NLimit::MeterSnapshot& meters)
{
    latestMeters = meters;
    processor.getDsp().copyHistory(history);
    repaint();
}

void LimiterOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED well
    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.18f), bounds.getX(), bounds.getY(),
                                           kSurfaceWell.brighter(0.04f), bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle(bounds, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);

    // Split into waveform plot (left) and telemetry panel (right)
    auto inner = getLocalBounds().reduced(8, 6);
    auto telemetryArea = inner.removeFromRight(158);
    inner.removeFromRight(8);
    const auto plot = inner.toFloat();

    // Vertical divider
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawVerticalLine(telemetryArea.getX() - 4, bounds.getY() + 8.0f, bounds.getBottom() - 8.0f);

    const float ceilingDb = getParamPlain(processor.getState(), NLimit::params::ceiling, -1.0f);
    const int algoIdx = juce::jlimit(0, NLimit::params::kAlgoCount - 1,
                                     static_cast<int>(std::lround(getParamPlain(processor.getState(), NLimit::params::algorithm, 0.0f))));
    const bool tpOn = getParamPlain(processor.getState(), NLimit::params::truePeak, 1.0f) > 0.5f;

    auto dbToY = [&](float db) -> float {
        const float norm = juce::jlimit(0.0f, 1.0f, (db + 42.0f) / 42.0f);
        return plot.getBottom() - norm * (plot.getHeight() - 24.0f);
    };

    // Horizontal dB grid lines
    const std::array<float, 5> gridDbs { 0.0f, -6.0f, -12.0f, -24.0f, -36.0f };
    g.setFont(juce::Font(juce::FontOptions(8.5f)));
    for (float db : gridDbs)
    {
        const float y = dbToY(db);
        g.setColour(kCardBorder.withAlpha(db == 0.0f ? 0.65f : 0.35f));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX() + 26.0f, plot.getRight());
        g.setColour(kTextDim);
        g.drawText(juce::String(static_cast<int>(db)), static_cast<int>(plot.getX()), juce::roundToInt(y) - 6, 24, 12,
                   juce::Justification::centredRight);
    }

    // Plot region (to the right of dB labels)
    const auto wavePlot = plot.withLeft(plot.getX() + 28.0f);
    const int N = NLimit::Processor::kHistorySize;

    // Input waveform silhouette + Output waveform + GR curve
    juce::Path inFill, outFill, outStroke, grFill, grStroke;
    const float yBottom = wavePlot.getBottom();
    const float yTop = dbToY(0.0f);

    inFill.startNewSubPath(wavePlot.getX(), yBottom);
    outFill.startNewSubPath(wavePlot.getX(), yBottom);
    grFill.startNewSubPath(wavePlot.getX(), yTop);

    for (int i = 0; i < N; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(N - 1);
        const float x = wavePlot.getX() + t * wavePlot.getWidth();
        const auto& fr = history[static_cast<size_t>(i)];

        const float yIn  = dbToY(fr.inPeakDb);
        const float yOut = dbToY(fr.outPeakDb);
        // Map GR (0..-18 dB) cleanly across top 65% of plot
        const float grNorm = juce::jlimit(0.0f, 1.0f, -fr.grDb / 18.0f);
        const float yGr = yTop + grNorm * (wavePlot.getHeight() * 0.65f);

        inFill.lineTo(x, yIn);
        outFill.lineTo(x, yOut);
        grFill.lineTo(x, yGr);

        if (i == 0)
        {
            outStroke.startNewSubPath(x, yOut);
            grStroke.startNewSubPath(x, yGr);
        }
        else
        {
            outStroke.lineTo(x, yOut);
            grStroke.lineTo(x, yGr);
        }
    }

    inFill.lineTo(wavePlot.getRight(), yBottom);
    inFill.closeSubPath();
    outFill.lineTo(wavePlot.getRight(), yBottom);
    outFill.closeSubPath();
    grFill.lineTo(wavePlot.getRight(), yTop);
    grFill.closeSubPath();

    // Draw input silhouette
    g.setColour(kSky.withAlpha(0.14f));
    g.fillPath(inFill);

    // Draw output waveform fill with gold gradient
    g.setGradientFill(juce::ColourGradient(kGold.withAlpha(0.32f), wavePlot.getX(), yTop,
                                           kGold.withAlpha(0.04f), wavePlot.getX(), yBottom, false));
    g.fillPath(outFill);
    g.setColour(kGold.withAlpha(0.85f));
    g.strokePath(outStroke, juce::PathStrokeType(1.4f));

    // Draw GR curve from top downward (amber -> red glow)
    g.setGradientFill(juce::ColourGradient(kRedAlert.withAlpha(0.30f), wavePlot.getX(), yTop,
                                           kAmber.withAlpha(0.10f), wavePlot.getX(), yTop + wavePlot.getHeight() * 0.65f, false));
    g.fillPath(grFill);
    g.setColour(kAmber.interpolatedWith(kRedAlert, 0.45f));
    g.strokePath(grStroke, juce::PathStrokeType(1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Dashed Ceiling Line
    const float yCeil = dbToY(ceilingDb);
    g.setColour(kCoral.withAlpha(0.85f));
    const float dashLengths[2] = { 5.0f, 4.0f };
    g.drawDashedLine(juce::Line<float>(wavePlot.getX(), yCeil, wavePlot.getRight(), yCeil), dashLengths, 2, 1.2f);

    // Ceiling pill on right of plot (clamped below status pill strip so pills never overlap border or each other)
    const juce::String ceilTxt = juce::String(ceilingDb, 1) + " dBTP";
    const float ceilPillY = juce::jlimit(yTop + 2.0f, plot.getBottom() - 16.0f, yCeil - 7.5f);
    const auto ceilPill = juce::Rectangle<float>(wavePlot.getRight() - 58.0f, ceilPillY, 56.0f, 15.0f);
    g.setColour(kSurfaceWell.withAlpha(0.88f));
    g.fillRoundedRectangle(ceilPill, 3.0f);
    g.setColour(kCoral.withAlpha(0.75f));
    g.drawRoundedRectangle(ceilPill, 3.0f, 0.8f);
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kCoral.brighter(0.2f));
    g.drawText(ceilTxt, ceilPill, juce::Justification::centred);

    // Top-left OLED status pills (dedicated header strip cleanly above the 0 dB graph border)
    auto pillRow = juce::Rectangle<int>(static_cast<int>(wavePlot.getX()) + 2, static_cast<int>(plot.getY()) + 1,
                                        std::max(120, static_cast<int>(wavePlot.getWidth()) - 4), 15);
    auto drawPill = [&](const juce::String& text, juce::Colour col)
    {
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        const int pw = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), text) + 12;
        const auto pr = pillRow.removeFromLeft(pw).toFloat();
        g.setColour(col.withAlpha(0.14f));
        g.fillRoundedRectangle(pr, 3.0f);
        g.setColour(col.withAlpha(0.50f));
        g.drawRoundedRectangle(pr, 3.0f, 0.8f);
        g.setColour(col.brighter(0.2f));
        g.drawText(text, pr, juce::Justification::centred);
        pillRow.removeFromLeft(5);
    };

    drawPill(NLimit::params::kAlgoNames[static_cast<size_t>(algoIdx)], kGold);
    drawPill(tpOn ? "TRUE PEAK ISP" : "SAMPLE PEAK", tpOn ? kEmerald : kTextMuted);
    drawPill("OS " + juce::String(latestMeters.effectiveOs) + "x", kCyan);

    const int lufsTargetIdx = juce::jlimit(0, NLimit::params::kLufsTargetCount - 1,
        static_cast<int>(std::lround(getParamPlain(processor.getState(), NLimit::params::lufsTarget, 0.0f))));
    if (lufsTargetIdx > 0)
        drawPill("TGT " + juce::String(NLimit::params::kLufsTargetNames[static_cast<size_t>(lufsTargetIdx)]) + " LUFS", kGold);

    // Right Telemetry Panel (LUFS / TP / GR / DR + Target Selector slot at bottom)
    auto tArea = telemetryArea.reduced(2, 2);
    auto drawMetricRow = [&](const juce::String& label, const juce::String& value, const juce::String& unit,
                             juce::Colour valCol, bool hero = false,
                             const juce::String& badgeText = {}, juce::Colour badgeCol = kTextDim)
    {
        const int rowH = hero ? 40 : 31;
        auto r = tArea.removeFromTop(rowH);
        g.setColour(kCardBg.withAlpha(0.65f));
        g.fillRoundedRectangle(r.toFloat().reduced(0.0f, 1.5f), 4.0f);

        auto top = r.removeFromTop(12).reduced(6, 0);
        g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(label, top, juce::Justification::centredLeft);
        if (badgeText.isNotEmpty())
        {
            g.setColour(badgeCol);
            g.drawText(badgeText, top, juce::Justification::centredRight);
        }

        auto bot = r.reduced(6, 0);
        g.setFont(juce::Font(juce::FontOptions(hero ? 16.5f : 13.0f, juce::Font::bold)));
        g.setColour(valCol);
        g.drawText(value, bot, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextDim);
        g.drawText(unit, bot, juce::Justification::centredRight);
    };

    juce::String deltaBadge;
    juce::Colour deltaCol = kTextDim;
    if (lufsTargetIdx > 0)
    {
        const float targetLufs = NLimit::params::kLufsTargetValues[static_cast<size_t>(lufsTargetIdx)];
        if (latestMeters.lufsIntegrated > -69.5f)
        {
            const float deltaLu = latestMeters.lufsIntegrated - targetLufs;
            deltaBadge = (deltaLu >= 0.0f ? "+" : "") + juce::String(deltaLu, 1) + " LU";
            if (std::abs(deltaLu) <= 1.0f)
                deltaCol = kEmerald;
            else if (deltaLu > 2.5f)
                deltaCol = kRedAlert;
            else if (deltaLu > 1.0f)
                deltaCol = kAmber;
            else if (deltaLu < -2.5f)
                deltaCol = kSky;
            else
                deltaCol = kGold;
        }
        else
        {
            deltaBadge = "-- LU";
            deltaCol = kTextDim;
        }
    }

    drawMetricRow("INTEGRATED", fmtLufs(latestMeters.lufsIntegrated), "LUFS", kTextMain, true, deltaBadge, deltaCol);
    drawMetricRow("SHORT-TERM", fmtLufs(latestMeters.lufsShortTerm),  "LUFS", kGold);
    drawMetricRow("MOMENTARY",  fmtLufs(latestMeters.lufsMomentary),  "LUFS", kSky);

    const float maxTp = std::max(latestMeters.maxTruePeakL, latestMeters.maxTruePeakR);
    const bool tpOver = maxTp > ceilingDb + 0.08f;
    drawMetricRow("TRUE PEAK MAX", fmtPeak(maxTp), "dBTP", tpOver ? kRedAlert : kEmerald);

    const juce::String grTxt = (latestMeters.grDb < -0.05f) ? juce::String(latestMeters.grDb, 1) : "0.0";
    drawMetricRow("GAIN REDUCTION", grTxt, "dB", (latestMeters.grDb < -0.2f) ? kAmber : kTextMuted);

    const juce::String drTxt = (latestMeters.dynamicRangeDb > 0.1f) ? ("DR " + juce::String(latestMeters.dynamicRangeDb, 1)) : "--";
    drawMetricRow("DYNAMIC RANGE", drTxt, "dB", kCyan);
}

// ============================================================================
// Vertical Stereo IN / GR / OUT LED Meter Bridge
// ============================================================================
void LimiterMeterBridge::setMeters(const NLimit::MeterSnapshot& m, float ceilingDb)
{
    snap = m;
    currentCeilingDb = ceilingDb;

    auto smooth = [](float cur, float target) {
        return (target > cur) ? (cur * 0.35f + target * 0.65f) : (cur * 0.84f + target * 0.16f);
    };
    smoothInL  = smooth(smoothInL,  m.inPeakDbL);
    smoothInR  = smooth(smoothInR,  m.inPeakDbR);
    smoothOutL = smooth(smoothOutL, m.truePeakDbL);
    smoothOutR = smooth(smoothOutR, m.truePeakDbR);
    smoothGr   = (m.grDb < smoothGr) ? (smoothGr * 0.35f + m.grDb * 0.65f) : (smoothGr * 0.85f + m.grDb * 0.15f);

    holdInL  = std::max(m.inPeakDbL,   holdInL  - 0.35f);
    holdInR  = std::max(m.inPeakDbR,   holdInR  - 0.35f);
    holdOutL = std::max(m.truePeakDbL, holdOutL - 0.35f);
    holdOutR = std::max(m.truePeakDbR, holdOutR - 0.35f);

    repaint();
}

void LimiterMeterBridge::drawLedBar(juce::Graphics& g, juce::Rectangle<float> r,
                                    float levelDb, float peakDb, float ceilingDb, bool showCeiling)
{
    using namespace nbundle::theme;
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(r, 2.5f);
    g.setColour(kCardBorder.withAlpha(0.7f));
    g.drawRoundedRectangle(r, 2.5f, 0.7f);

    const auto inner = r.reduced(1.5f);
    constexpr int numSegs = 36;
    const float segGap = 1.5f;
    const float segH = (inner.getHeight() - segGap * (numSegs - 1)) / static_cast<float>(numSegs);

    auto dbToNorm = [](float db) {
        return juce::jlimit(0.0f, 1.0f, (db + 48.0f) / 48.0f);
    };

    const float lvlNorm = dbToNorm(levelDb);
    const float pkNorm  = dbToNorm(peakDb);

    for (int s = 0; s < numSegs; ++s)
    {
        const float frac = static_cast<float>(s + 1) / static_cast<float>(numSegs);
        const float y = inner.getBottom() - static_cast<float>(s + 1) * segH - static_cast<float>(s) * segGap;
        const auto segRect = juce::Rectangle<float>(inner.getX(), y, inner.getWidth(), segH);

        juce::Colour c = kEmerald;
        if (frac > 0.92f)      c = kRedAlert;
        else if (frac > 0.78f) c = kGold;

        const bool lit = (frac <= lvlNorm + 0.015f);
        g.setColour(lit ? c : c.withAlpha(0.10f));
        g.fillRoundedRectangle(segRect, 1.0f);
    }

    // Peak hold tick
    if (pkNorm > 0.02f)
    {
        const float py = inner.getBottom() - pkNorm * inner.getHeight();
        g.setColour(kTextMain);
        g.fillRect(inner.getX(), py - 1.0f, inner.getWidth(), 2.0f);
    }

    if (showCeiling)
    {
        const float cy = inner.getBottom() - dbToNorm(ceilingDb) * inner.getHeight();
        g.setColour(kCoral);
        g.fillRect(inner.getX() - 1.0f, cy - 0.8f, inner.getWidth() + 2.0f, 1.6f);
    }
}

void LimiterMeterBridge::drawGrLedBar(juce::Graphics& g, juce::Rectangle<float> r, float grDb, float maxGrDb)
{
    using namespace nbundle::theme;
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(r, 2.5f);
    g.setColour(kCardBorder.withAlpha(0.7f));
    g.drawRoundedRectangle(r, 2.5f, 0.7f);

    const auto inner = r.reduced(1.5f);
    constexpr int numSegs = 36;
    const float segGap = 1.5f;
    const float segH = (inner.getHeight() - segGap * (numSegs - 1)) / static_cast<float>(numSegs);

    const float grNorm = juce::jlimit(0.0f, 1.0f, -grDb / 18.0f);
    const float pkNorm = juce::jlimit(0.0f, 1.0f, -maxGrDb / 18.0f);

    for (int s = 0; s < numSegs; ++s)
    {
        const float frac = static_cast<float>(s + 1) / static_cast<float>(numSegs);
        const float y = inner.getY() + static_cast<float>(s) * (segH + segGap);
        const auto segRect = juce::Rectangle<float>(inner.getX(), y, inner.getWidth(), segH);

        const juce::Colour c = (frac > 0.55f) ? kRedAlert : kAmber;
        const bool lit = (grNorm > 0.005f && frac <= grNorm + 0.015f);
        g.setColour(lit ? c : c.withAlpha(0.10f));
        g.fillRoundedRectangle(segRect, 1.0f);
    }

    if (pkNorm > 0.01f)
    {
        const float py = inner.getY() + pkNorm * inner.getHeight();
        g.setColour(kRedAlert.brighter(0.25f));
        g.fillRect(inner.getX(), py - 1.0f, inner.getWidth(), 2.0f);
    }
}

void LimiterMeterBridge::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    nbundle::drawCard(g, getLocalBounds(), "METERS", kGold);

    auto area = getLocalBounds().reduced(10, 8);
    area.removeFromTop(20); // below card title

    // Column headers
    auto hdr = area.removeFromTop(16);
    const int colW = area.getWidth() / 3;
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("IN",  hdr.removeFromLeft(colW), juce::Justification::centred);
    g.setColour(kAmber);
    g.drawText("GR",  hdr.removeFromLeft(colW), juce::Justification::centred);
    g.setColour(kGold);
    g.drawText("OUT", hdr, juce::Justification::centred);

    // Bottom numeric readouts
    auto foot = area.removeFromBottom(44);
    area.removeFromBottom(6);

    const float barTop = static_cast<float>(area.getY());
    const float barH   = static_cast<float>(area.getHeight());
    const float x0     = static_cast<float>(area.getX());
    const float cw     = static_cast<float>(area.getWidth()) / 3.0f;

    // IN stereo bars
    drawLedBar(g, { x0 + 4.0f,            barTop, (cw - 12.0f) * 0.5f, barH }, smoothInL, holdInL, currentCeilingDb, false);
    drawLedBar(g, { x0 + 6.0f + (cw - 12.0f) * 0.5f, barTop, (cw - 12.0f) * 0.5f, barH }, smoothInR, holdInR, currentCeilingDb, false);

    // GR bar
    drawGrLedBar(g, { x0 + cw + 7.0f, barTop, cw - 14.0f, barH }, smoothGr, snap.maxGrDb);

    // OUT stereo bars
    drawLedBar(g, { x0 + cw * 2.0f + 4.0f,            barTop, (cw - 12.0f) * 0.5f, barH }, smoothOutL, holdOutL, currentCeilingDb, true);
    drawLedBar(g, { x0 + cw * 2.0f + 6.0f + (cw - 12.0f) * 0.5f, barTop, (cw - 12.0f) * 0.5f, barH }, smoothOutR, holdOutR, currentCeilingDb, true);

    // Footer numeric pills
    auto footRow1 = foot.removeFromTop(20);
    auto footRow2 = foot.removeFromTop(20);
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));

    const float inMax  = std::max(snap.inPeakDbL, snap.inPeakDbR);
    const float outMax = std::max(snap.truePeakDbL, snap.truePeakDbR);

    g.setColour(kTextMuted);
    g.drawText("IN",  footRow1.removeFromLeft(colW), juce::Justification::centred);
    g.drawText("MAX", footRow1.removeFromLeft(colW), juce::Justification::centred);
    g.drawText("TP",  footRow1, juce::Justification::centred);

    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.setColour(kTextMain);
    g.drawText(fmtPeak(inMax), footRow2.removeFromLeft(colW), juce::Justification::centred);
    g.setColour(snap.maxGrDb < -0.2f ? kAmber : kTextMuted);
    g.drawText(juce::String(snap.maxGrDb, 1), footRow2.removeFromLeft(colW), juce::Justification::centred);
    g.setColour(outMax > currentCeilingDb + 0.08f ? kRedAlert : kEmerald);
    g.drawText(fmtPeak(outMax), footRow2, juce::Justification::centred);
}

// ============================================================================
// Main Plugin Editor
// ============================================================================
NLimitAudioProcessorEditor::NLimitAudioProcessorEditor(NLimitAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);

    auto attachSlider = [&](juce::Slider& s, const char* id, const juce::String& accentHex, bool bipolar, double defVal)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        addAndMakeVisible(s);
        sliderAttachments.push_back(std::make_unique<SliderAttachment>(processor.getState(), id, s));
    };

    auto attachToggle = [&](juce::ToggleButton& b, const char* id, const juce::String& accentHex, bool solidOn = false)
    {
        b.getProperties().set("accent", accentHex);
        b.getProperties().set("solidOn", solidOn);
        addAndMakeVisible(b);
        buttonAttachments.push_back(std::make_unique<ButtonAttachment>(processor.getState(), id, b));
    };

    // Header bar
    powerBtn.getProperties().set("powerIcon", true);
    attachToggle(powerBtn, NLimit::params::limitIn, "eab354", true);

    prevPresetBtn.onClick = [this] {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() - 1 + n) % n);
            currentUserPresetPath.clear();
            updatePresetDisplay();
        }
    };
    nextPresetBtn.onClick = [this] {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() + 1) % n);
            currentUserPresetPath.clear();
            updatePresetDisplay();
        }
    };
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    presetDisplay.onClick = [this] {
        if (presetBrowser) presetBrowser->open();
    };

    addAndMakeVisible(prevPresetBtn);
    addAndMakeVisible(presetDisplay);
    addAndMakeVisible(nextPresetBtn);
    addAndMakeVisible(savePresetBtn);

    slotABtn.setClickingTogglesState(false);
    slotBBtn.setClickingTogglesState(false);
    slotABtn.onClick  = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick  = [this] { processor.selectSlot(true);  refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    undoBtn.onClick   = [this] { processor.getUndoManager().undo(); };
    redoBtn.onClick   = [this] { processor.getUndoManager().redo(); };

    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    attachToggle(unityBtn, NLimit::params::unity, "42c288", false);
    attachToggle(deltaBtn, NLimit::params::delta, "e87b4a", false);

    osBtn.getProperties().set("accent", "42b8d4");
    osBtn.onClick = [this] {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NLimit::params::oversampling, 2.0f)));
        setParamNormalized(processor.getState(), NLimit::params::oversampling, static_cast<float>((cur + 1) % NLimit::params::kOsCount));
        refreshControlStates();
    };
    addAndMakeVisible(osBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    resetMetersBtn.setTooltip("Reset LUFS & Peak Hold");
    resetMetersBtn.onClick = [this] { processor.getDspMutable().resetMeters(); };
    addAndMakeVisible(resetMetersBtn);

    // Visualizers
    oledDisplay = std::make_unique<LimiterOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);

    lufsTargetBtn.getProperties().set("accent", "eab354");
    lufsTargetBtn.setTooltip("Cycle Loudness Target (OFF / -14 / -16 / -9 / -23 LUFS)");
    lufsTargetBtn.onClick = [this] {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NLimit::params::lufsTarget, 0.0f)));
        setParamNormalized(processor.getState(), NLimit::params::lufsTarget, static_cast<float>((cur + 1) % NLimit::params::kLufsTargetCount));
        refreshControlStates();
    };
    addAndMakeVisible(lufsTargetBtn);

    addAndMakeVisible(meterBridge);

    // Algorithm & Output Card
    for (int i = 0; i < NLimit::params::kAlgoCount; ++i)
    {
        algoBtns[static_cast<size_t>(i)].setButtonText(NLimit::params::kAlgoNames[static_cast<size_t>(i)]);
        algoBtns[static_cast<size_t>(i)].getProperties().set("accent", "eab354");
        algoBtns[static_cast<size_t>(i)].onClick = [this, i] {
            setParamNormalized(processor.getState(), NLimit::params::algorithm, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(algoBtns[static_cast<size_t>(i)]);
    }

    attachToggle(truePeakBtn, NLimit::params::truePeak,    "42c288", false);
    attachToggle(autoRelBtn,  NLimit::params::autoRelease, "eab354", false);

    for (int i = 0; i < NLimit::params::kDitherCount; ++i)
    {
        ditherBtns[static_cast<size_t>(i)].setButtonText(NLimit::params::kDitherNames[static_cast<size_t>(i)]);
        ditherBtns[static_cast<size_t>(i)].getProperties().set("accent", "4ea8e8");
        ditherBtns[static_cast<size_t>(i)].onClick = [this, i] {
            setParamNormalized(processor.getState(), NLimit::params::dither, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(ditherBtns[static_cast<size_t>(i)]);
    }

    for (int i = 0; i < NLimit::params::kDitherShapeCount; ++i)
    {
        ditherShapeBtns[static_cast<size_t>(i)].setButtonText(NLimit::params::kDitherShapeNames[static_cast<size_t>(i)]);
        ditherShapeBtns[static_cast<size_t>(i)].getProperties().set("accent", "42b8d4");
        ditherShapeBtns[static_cast<size_t>(i)].onClick = [this, i] {
            setParamNormalized(processor.getState(), NLimit::params::ditherShape, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(ditherShapeBtns[static_cast<size_t>(i)]);
    }

    // Limiter Knobs
    attachSlider(inputGainSlider,     NLimit::params::inputGain,     "eab354", false, 0.0);
    attachSlider(ceilingSlider,       NLimit::params::ceiling,       "e87b4a", false, -1.0);
    attachSlider(punchSlider,         NLimit::params::punch,         "f0a038", false, 25.0);
    attachSlider(linkSlider,          NLimit::params::channelLink,   "4ea8e8", false, 100.0);
    attachSlider(transientLinkSlider, NLimit::params::transientLink, "42b8d4", false, 100.0);
    attachSlider(lookaheadSlider,     NLimit::params::lookahead,     "42b8d4", false, 2.0);
    attachSlider(attackSlider,        NLimit::params::attack,        "eab354", false, 1.0);
    attachSlider(releaseSlider,       NLimit::params::release,       "42c288", false, 120.0);

    // Unified Overlay Preset Browser
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName = "nLimit";
        adapter.filePatterns = "*.nlimitpreset;*.xml";
        adapter.getUserDirectory = [] { return getUserPresetDir(); };
        adapter.listPresets = []
        {
            std::vector<nbundle::PresetEntry> entries;
            const auto& factory = NLimit::presets::kFactoryPresets;
            entries.reserve(factory.size() + 16);
            for (size_t i = 0; i < factory.size(); ++i)
            {
                nbundle::PresetEntry e;
                e.key = "factory:" + juce::String(static_cast<int>(i));
                e.name = factory[i].name;
                e.category = nbundle::cleanCategoryName(factory[i].category);
                e.isUser = false;
                e.factoryIndex = static_cast<int>(i);
                entries.push_back(std::move(e));
            }
            const auto userDir = getUserPresetDir();
            if (userDir.isDirectory())
            {
                auto files = userDir.findChildFiles(juce::File::findFiles, true, "*.nlimitpreset;*.xml");
                files.sort();
                for (const auto& f : files)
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
        adapter.getCurrentKey = [this]
        {
            if (currentUserPresetPath.isNotEmpty())
                return "user:" + currentUserPresetPath;
            return "factory:" + juce::String(processor.getCurrentProgram());
        };
        adapter.loadPreset = [this](const nbundle::PresetEntry& entry, juce::String& statusOut)
        {
            if (entry.isUser)
            {
                if (processor.loadPresetFromFile(entry.file))
                {
                    currentUserPresetPath = entry.file.getFullPathName();
                    statusOut = "Loaded user preset: " + entry.name;
                    updatePresetDisplay();
                    return true;
                }
                statusOut = "Failed to load preset.";
                return false;
            }
            processor.setCurrentProgram(entry.factoryIndex);
            currentUserPresetPath.clear();
            statusOut = "Loaded: " + entry.name;
            updatePresetDisplay();
            return true;
        };
        adapter.onSaveAs = [this] { savePresetDialog(); };
        adapter.onInit = [this] {
            processor.setCurrentProgram(0);
            currentUserPresetPath.clear();
            updatePresetDisplay();
        };
        adapter.importPreset = [this](const juce::File& file, juce::String& statusOut)
        {
            if (processor.loadPresetFromFile(file))
            {
                currentUserPresetPath = file.getFullPathName();
                statusOut = "Imported: " + file.getFileNameWithoutExtension();
                updatePresetDisplay();
                return true;
            }
            statusOut = "Invalid preset file.";
            return false;
        };
        adapter.onPresetChanged = [this] {
            updatePresetDisplay();
            refreshControlStates();
        };

        presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
        addChildComponent(*presetBrowser);
    }

    setSize(kBaseWidth, kBaseHeight);
    const int savedScaleIdx = nbundle::nearestScaleIndex(nbundle::loadSavedUiScale("nLimit", 1.0f), kScaleFactors);
    applyUiScale(savedScaleIdx, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NLimitAudioProcessorEditor::~NLimitAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NLimitAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("Audio/Presets/nBundle Audio/nLimit");
    dir.createDirectory();
    return dir;
}

void NLimitAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = juce::jlimit(0, 3, newScaleIndex);
    const float sc = kScaleFactors[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    setScaleFactor(sc);
    setSize(kBaseWidth, kBaseHeight);
    if (persist)
        nbundle::saveUiScale("nLimit", sc);
}

void NLimitAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nLimit Preset", getUserPresetDir(), "*.nlimitpreset;*.xml");
    juce::Component::SafePointer<NLimitAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis](const juce::FileChooser& fc)
        {
            if (safeThis == nullptr)
                return;
            auto file = fc.getResult();
            if (file != juce::File())
            {
                if (!file.hasFileExtension("nlimitpreset") && !file.hasFileExtension("xml"))
                    file = file.withFileExtension("nlimitpreset");
                if (safeThis->processor.savePresetToFile(file))
                {
                    safeThis->currentUserPresetPath = file.getFullPathName();
                    safeThis->updatePresetDisplay();
                    if (safeThis->presetBrowser && safeThis->presetBrowser->isVisible())
                        safeThis->presetBrowser->refresh();
                }
            }
        });
}

void NLimitAudioProcessorEditor::updatePresetDisplay()
{
    const auto name = processor.getCurrentPresetName();
    if (currentUserPresetPath.isNotEmpty())
    {
        presetDisplay.setContent("USER", name, "User", nbundle::theme::kSky);
    }
    else
    {
        const int idx = processor.getCurrentProgram();
        juce::String cat;
        if (idx >= 0 && idx < static_cast<int>(NLimit::presets::kFactoryPresets.size()))
            cat = nbundle::cleanCategoryName(NLimit::presets::kFactoryPresets[static_cast<size_t>(idx)].category);
        presetDisplay.setContent("FACTORY", name, cat, nbundle::theme::kGold);
    }
}

void NLimitAudioProcessorEditor::refreshControlStates()
{
    auto& st = processor.getState();

    const int algoIdx = juce::jlimit(0, NLimit::params::kAlgoCount - 1,
                                     static_cast<int>(std::lround(getParamPlain(st, NLimit::params::algorithm, 0.0f))));
    for (int i = 0; i < NLimit::params::kAlgoCount; ++i)
        algoBtns[static_cast<size_t>(i)].setToggleState(i == algoIdx, juce::dontSendNotification);

    const int ditherIdx = juce::jlimit(0, NLimit::params::kDitherCount - 1,
                                       static_cast<int>(std::lround(getParamPlain(st, NLimit::params::dither, 0.0f))));
    for (int i = 0; i < NLimit::params::kDitherCount; ++i)
        ditherBtns[static_cast<size_t>(i)].setToggleState(i == ditherIdx, juce::dontSendNotification);

    const int shapeIdx = juce::jlimit(0, NLimit::params::kDitherShapeCount - 1,
                                      static_cast<int>(std::lround(getParamPlain(st, NLimit::params::ditherShape, 0.0f))));
    for (int i = 0; i < NLimit::params::kDitherShapeCount; ++i)
    {
        auto& btn = ditherShapeBtns[static_cast<size_t>(i)];
        btn.setToggleState(i == shapeIdx, juce::dontSendNotification);
        btn.setEnabled(ditherIdx > 0);
        btn.setAlpha(ditherIdx > 0 ? 1.0f : 0.45f);
    }

    const int targetIdx = juce::jlimit(0, NLimit::params::kLufsTargetCount - 1,
                                       static_cast<int>(std::lround(getParamPlain(st, NLimit::params::lufsTarget, 0.0f))));
    lufsTargetBtn.setButtonText(targetIdx == 0
        ? "TGT: OFF"
        : ("TGT: " + juce::String(NLimit::params::kLufsTargetNames[static_cast<size_t>(targetIdx)]) + " LUFS"));
    lufsTargetBtn.setToggleState(targetIdx > 0, juce::dontSendNotification);

    const int osIdx = juce::jlimit(0, NLimit::params::kOsCount - 1,
                                   static_cast<int>(std::lround(getParamPlain(st, NLimit::params::oversampling, 2.0f))));
    osBtn.setButtonText("OS " + juce::String(NLimit::params::kOsNames[static_cast<size_t>(osIdx)]));

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
}

void NLimitAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    const float ceilDb = getParamPlain(processor.getState(), NLimit::params::ceiling, -1.0f);

    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setMeters(currentMeters, ceilDb);

    refreshControlStates();
    repaint(controlsCardRect);
}

void NLimitAudioProcessorEditor::resized()
{
    // Header bar (height 48)
    const int hy = 11;
    const int hh = 26;
    powerBtn.setBounds(140, hy, 28, hh);
    prevPresetBtn.setBounds(176, hy, 22, hh);
    presetDisplay.setBounds(200, hy, 228, hh);
    nextPresetBtn.setBounds(430, hy, 22, hh);
    savePresetBtn.setBounds(456, hy, 44, hh);

    slotABtn.setBounds(510, hy, 24, hh);
    copyABBtn.setBounds(536, hy, 20, hh);
    slotBBtn.setBounds(558, hy, 24, hh);

    undoBtn.setBounds(592, hy, 44, hh);
    redoBtn.setBounds(638, hy, 44, hh);

    unityBtn.setBounds(692, hy, 52, hh);
    deltaBtn.setBounds(748, hy, 52, hh);
    osBtn.setBounds(806, hy, 58, hh);
    scaleBtn.setBounds(870, hy, 48, hh);
    resetMetersBtn.setBounds(924, hy, 44, hh);

    // Right vertical Meter Bridge
    meterBridge.setBounds(830, 58, 138, 490);

    // Recessed OLED Display
    if (oledDisplay)
        oledDisplay->setBounds(12, 58, 808, 242);
    // Compact LUFS Target selector inside bottom of OLED telemetry panel
    lufsTargetBtn.setBounds(12 + 644, 58 + 207, 154, 24);

    // Bottom Cards
    algoCardRect     = { 12,  310, 244, 238 };
    controlsCardRect = { 266, 310, 554, 238 };

    // Inside Algorithm & Output Card
    {
        const int ax = algoCardRect.getX() + 12;
        const int aw = algoCardRect.getWidth() - 24;
        int ay = algoCardRect.getY() + 28;
        for (int i = 0; i < NLimit::params::kAlgoCount; ++i)
        {
            algoBtns[static_cast<size_t>(i)].setBounds(ax, ay, aw, 20);
            ay += 22;
        }

        const int toggleY = algoCardRect.getY() + 146;
        const int halfW = (aw - 6) / 2;
        truePeakBtn.setBounds(ax, toggleY, halfW, 22);
        autoRelBtn.setBounds(ax + halfW + 6, toggleY, aw - halfW - 6, 22);

        const int ditherY = algoCardRect.getY() + 183;
        const int dW = (aw - 8) / 3;
        for (int i = 0; i < NLimit::params::kDitherCount; ++i)
            ditherBtns[static_cast<size_t>(i)].setBounds(ax + i * (dW + 4), ditherY, dW, 21);

        const int shapeY = algoCardRect.getY() + 208;
        for (int i = 0; i < NLimit::params::kDitherShapeCount; ++i)
            ditherShapeBtns[static_cast<size_t>(i)].setBounds(ax + i * (dW + 4), shapeY, dW, 21);
    }

    // Inside Limiter Controls Card
    {
        const int cx = controlsCardRect.getX() + 14;
        const int cw = controlsCardRect.getWidth() - 28;
        const int colW = cw / 4;

        // Top row: 4 main knobs (64x64)
        const int row1Y = controlsCardRect.getY() + 44;
        const int k1 = 64;
        inputGainSlider.setBounds(cx + colW * 0 + (colW - k1) / 2, row1Y, k1, k1);
        ceilingSlider.setBounds  (cx + colW * 1 + (colW - k1) / 2, row1Y, k1, k1);
        punchSlider.setBounds    (cx + colW * 2 + (colW - k1) / 2, row1Y, k1, k1);
        linkSlider.setBounds     (cx + colW * 3 + (colW - k1) / 2, row1Y, k1, k1);

        // Bottom row: 4 timing/link knobs (54x54) + info well on right
        const int row2Y = controlsCardRect.getY() + 154;
        const int k2 = 54;
        const int botColW = 99;
        lookaheadSlider.setBounds    (cx + botColW * 0 + (botColW - k2) / 2, row2Y, k2, k2);
        attackSlider.setBounds       (cx + botColW * 1 + (botColW - k2) / 2, row2Y, k2, k2);
        releaseSlider.setBounds      (cx + botColW * 2 + (botColW - k2) / 2, row2Y, k2, k2);
        transientLinkSlider.setBounds(cx + botColW * 3 + (botColW - k2) / 2, row2Y, k2, k2);

        infoWellRect = { cx + botColW * 4 + 4, row2Y - 12, cw - botColW * 4 - 4, 80 };
    }

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds());
}

void NLimitAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Top Header Bar
    g.setColour(kBgHeader);
    g.fillRect(0, 0, getWidth(), 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(getWidth()));

    drawBrandBadge(g, { 12, 4, 122, 40 }, "nLimit", "MASTERING LIMITER");

    // Cards
    nbundle::drawCard(g, algoCardRect,     "ALGORITHM & OUTPUT", kGold);
    nbundle::drawCard(g, controlsCardRect, "MASTERING LIMITER",  kGold);

    // Subtle divider & Dither label inside Algorithm card
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawHorizontalLine(algoCardRect.getY() + 141,
                         static_cast<float>(algoCardRect.getX() + 12),
                         static_cast<float>(algoCardRect.getRight() - 12));
    g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
    g.setColour(kTextDim);
    g.drawText("TPDF DITHER & NOISE SHAPING", algoCardRect.getX() + 12, algoCardRect.getY() + 171, 180, 11, juce::Justification::centredLeft);

    // Knob labels & value readouts
    auto& st = processor.getState();
    const bool autoRel = getParamPlain(st, NLimit::params::autoRelease, 1.0f) > 0.5f;

    nbundle::drawKnobReadout(g, inputGainSlider, "INPUT GAIN", nbundle::fmtDb(inputGainSlider.getValue(), true));
    nbundle::drawKnobReadout(g, ceilingSlider,   "CEILING",    juce::String(ceilingSlider.getValue(), 2) + " dBTP");
    nbundle::drawKnobReadout(g, punchSlider,     "PUNCH",      nbundle::fmtPct(punchSlider.getValue()));
    nbundle::drawKnobReadout(g, linkSlider,      "REL LINK",   nbundle::fmtPct(linkSlider.getValue()));

    nbundle::drawKnobReadout(g, lookaheadSlider,     "LOOKAHEAD",  nbundle::fmtMs(lookaheadSlider.getValue()));
    nbundle::drawKnobReadout(g, attackSlider,        "ATTACK",     nbundle::fmtMs(attackSlider.getValue()));
    nbundle::drawKnobReadout(g, releaseSlider,       autoRel ? "REL (AUTO)" : "RELEASE",
                                 nbundle::fmtMs(releaseSlider.getValue()));
    nbundle::drawKnobReadout(g, transientLinkSlider, "TRN LINK",   nbundle::fmtPct(transientLinkSlider.getValue()));

    // Status info well in 4th column of bottom row
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(infoWellRect.toFloat(), 5.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(infoWellRect.toFloat().reduced(0.5f), 5.0f, 1.0f);

    const double sr = std::max(8000.0, processor.getActiveSampleRate());
    const double latMs = 1000.0 * static_cast<double>(currentMeters.latencySamples) / sr;
    const bool unityOn = getParamPlain(st, NLimit::params::unity, 0.0f) > 0.5f;

    auto ir = infoWellRect.reduced(8, 6);
    auto drawInfoLine = [&](const juce::String& k, const juce::String& v, juce::Colour c)
    {
        auto row = ir.removeFromTop(22);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(k, row, juce::Justification::centredLeft);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(c);
        g.drawText(v, row, juce::Justification::centredRight);
    };

    drawInfoLine("LATENCY", juce::String(latMs, 1) + " ms", kTextMain);
    drawInfoLine("SAMPLES", juce::String(currentMeters.latencySamples) + " smp", kCyan);
    drawInfoLine("UNITY",   unityOn ? nbundle::fmtDb(currentMeters.unityTrimDb, true) : "OFF",
                 unityOn ? kEmerald : kTextDim);
}

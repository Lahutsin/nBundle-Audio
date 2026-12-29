#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseW = 1040;
constexpr int kBaseH = 600;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };
constexpr float kMinSpecHz = 20.0f;
constexpr float kMaxSpecHz = 20000.0f;
constexpr float kMinSpecDb = -96.0f;
constexpr float kMaxSpecDb = 0.0f;
} // namespace

//==============================================================================
// SpectralRestorationOled
//==============================================================================
SpectralRestorationOled::SpectralRestorationOled(NCleanAudioProcessor& proc)
    : processor(proc)
{
    setTooltip("Real-time Input (amber), Cleaned Output (cyan), Noise Floor (dashed gold). Drag the 5 emerald nodes vertically to shape per-band threshold (-18..+18 dB); double-click to reset.");
}

void SpectralRestorationOled::updateData(const NClean::MeterSnapshot& snap,
                                         float rumbleHz,
                                         int deHumMode,
                                         float deHumAmt,
                                         int deHumHarm,
                                         int denoiseMode,
                                         float denoiseRedDb,
                                         float dereverbAmt,
                                         int listenMode,
                                         bool powerOn)
{
    latest = snap;
    curRumbleHz = rumbleHz;
    curDeHumMode = deHumMode;
    curDeHumAmt = deHumAmt;
    curDeHumHarm = deHumHarm;
    curDenoiseMode = denoiseMode;
    curDenoiseRed = denoiseRedDb;
    curDereverbAmt = dereverbAmt;
    curListenMode = listenMode;
    curPowerOn = powerOn;
    pulsePhase += 0.16f;
    if (pulsePhase > 6.283185f)
        pulsePhase -= 6.283185f;
    repaint();
}

juce::Rectangle<float> SpectralRestorationOled::getPlotRect() const noexcept
{
    const auto b = getLocalBounds().toFloat();
    return { 36.0f, 36.0f, b.getWidth() - 48.0f, b.getHeight() - 56.0f };
}

float SpectralRestorationOled::nodeOffsetToY(float offsetDb, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp(offsetDb / 18.0f, -1.0f, 1.0f);
    return plot.getCentreY() - norm * (plot.getHeight() * 0.38f);
}

float SpectralRestorationOled::yToNodeOffset(float y, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((plot.getCentreY() - y) / std::max(1.0f, plot.getHeight() * 0.38f), -1.0f, 1.0f);
    return std::round(norm * 18.0f * 2.0f) * 0.5f;
}

int SpectralRestorationOled::hitTestThreshNode(juce::Point<float> pos, juce::Rectangle<float> plot) const noexcept
{
    static constexpr std::array<float, NClean::kThreshBands> kNodeHz { 120.0f, 500.0f, 1500.0f, 4000.0f, 10000.0f };
    for (int i = 0; i < NClean::kThreshBands; ++i)
    {
        const float x = freqToX(kNodeHz[static_cast<size_t>(i)], plot);
        const float y = nodeOffsetToY(processor.getDsp().getBandThresholdOffsetDb(i), plot);
        if (pos.getDistanceFrom({ x, y }) <= 11.0f)
            return i;
    }
    return -1;
}

void SpectralRestorationOled::mouseMove(const juce::MouseEvent& e)
{
    hovering = true;
    hoverPt = e.position;
    hoveredNode = hitTestThreshNode(e.position, getPlotRect());
    setMouseCursor(hoveredNode >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void SpectralRestorationOled::mouseDown(const juce::MouseEvent& e)
{
    const auto plot = getPlotRect();
    draggedNode = hitTestThreshNode(e.position, plot);
    if (draggedNode >= 0)
        mouseDrag(e);
}

void SpectralRestorationOled::mouseDrag(const juce::MouseEvent& e)
{
    if (draggedNode < 0) return;
    const auto plot = getPlotRect();
    processor.getDsp().setBandThresholdOffsetDb(draggedNode, yToNodeOffset(e.position.y, plot));
    repaint();
}

void SpectralRestorationOled::mouseUp(const juce::MouseEvent&)
{
    draggedNode = -1;
    repaint();
}

void SpectralRestorationOled::mouseDoubleClick(const juce::MouseEvent& e)
{
    const int hit = hitTestThreshNode(e.position, getPlotRect());
    if (hit >= 0)
    {
        processor.getDsp().setBandThresholdOffsetDb(hit, 0.0f);
        repaint();
    }
}

void SpectralRestorationOled::mouseExit(const juce::MouseEvent&)
{
    hovering = false;
    hoveredNode = -1;
    setMouseCursor(juce::MouseCursor::NormalCursor);
    repaint();
}

float SpectralRestorationOled::freqToX(float hz, juce::Rectangle<float> plot) const noexcept
{
    const float clamped = std::clamp(hz, kMinSpecHz, kMaxSpecHz);
    const float norm = std::log(clamped / kMinSpecHz) / std::log(kMaxSpecHz / kMinSpecHz);
    return plot.getX() + norm * plot.getWidth();
}

float SpectralRestorationOled::xToFreq(float x, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return kMinSpecHz * std::pow(kMaxSpecHz / kMinSpecHz, norm);
}

float SpectralRestorationOled::dbToY(float db, juce::Rectangle<float> plot) const noexcept
{
    const float clamped = std::clamp(db, kMinSpecDb, kMaxSpecDb);
    const float norm = (clamped - kMinSpecDb) / (kMaxSpecDb - kMinSpecDb);
    return plot.getBottom() - norm * plot.getHeight();
}

void SpectralRestorationOled::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();
    drawOledFrame(g, b, latest.isLearning ? kCoral : kGold, 7.0f);

    // Top Telemetry Strip
    {
        juce::String statusText;
        juce::Colour statusCol = kEmerald;

        if (!curPowerOn || curListenMode == 3)
        {
            statusText = "BYPASSED";
            statusCol = kTextMuted;
        }
        else if (latest.isLearning)
        {
            statusText = "LEARNING NOISE PROFILE...";
            statusCol = kCoral.interpolatedWith(kGoldBright, 0.5f + 0.5f * std::sin(pulsePhase));
        }
        else if (curListenMode == 1)
        {
            statusText = "DIFF AUDITION (REMOVED DELTA)";
            statusCol = kAmber;
        }
        else if (curListenMode == 2)
        {
            statusText = "NOISE ONLY (SPECTRAL RESIDUAL)";
            statusCol = kCoral;
        }
        else if (curDenoiseMode == 2)
        {
            statusText = "NEURAL VOICE ISOLATOR (22-BAND GRU)";
            statusCol = kEmerald;
        }
        else if (curDenoiseMode == 1 && latest.hasLearnedProfile)
        {
            statusText = "LEARNED PROFILE ACTIVE";
            statusCol = kGold;
        }
        else
        {
            statusText = "ADAPTIVE SPECTRAL TRACKING";
            statusCol = kCyan;
        }

        // Status indicator dot
        g.setColour(statusCol);
        g.fillEllipse(14.0f, 11.5f, 6.5f, 6.5f);

        g.setFont(makeUiFont(10.0f, true));
        g.setColour(statusCol);
        g.drawText(statusText, 26, 6, 235, 18, juce::Justification::centredLeft, true);

        // Live telemetry pills: GR, DE-HUM, DE-CLICK, PDC
        auto drawPill = [&](float x, float w, const juce::String& txt, juce::Colour col, bool active)
        {
            const juce::Rectangle<float> pr(x, 7.0f, w, 16.0f);
            g.setColour(active ? col.withAlpha(0.16f) : kCtrlBg.withAlpha(0.65f));
            g.fillRoundedRectangle(pr, 3.5f);
            g.setColour(active ? col.withAlpha(0.65f) : kCardBorder);
            g.drawRoundedRectangle(pr, 3.5f, 0.8f);
            g.setFont(makeMonoFont(9.0f, true));
            g.setColour(active ? col.brighter(0.2f) : kTextDim);
            g.drawText(txt, pr, juce::Justification::centred);
        };

        const juce::String grTxt = "GR -" + juce::String(latest.avgReductionDb, 1) + " dB";
        drawPill(264.0f, 84.0f, grTxt, kAmber, latest.avgReductionDb > 0.3f && curPowerOn);

        const juce::String humTxt = (curDeHumMode == 0 || curDeHumAmt < 0.5f)
            ? "HUM OFF"
            : (juce::String(curDeHumMode == 1 ? "HUM 50Hz" : "HUM 60Hz")
               + (latest.humReductionDb > 0.3f ? (" -" + juce::String(latest.humReductionDb, 1)) : ""));
        drawPill(354.0f, 94.0f, humTxt, kCoral, curDeHumMode > 0 && curDeHumAmt >= 0.5f && curPowerOn);

        const juce::String clkTxt = (latest.recentClicks > 0)
            ? ("CLICKS: " + juce::String(latest.recentClicks))
            : "CLICKS: 0";
        drawPill(454.0f, 78.0f, clkTxt, kAmber, latest.clickActivity > 0.08f && curPowerOn);

        const double pdcMs = (static_cast<double>(latest.pdcSamples) / std::max(8000.0, latest.sampleRate)) * 1000.0;
        const juce::String pdcTxt = "PDC " + juce::String(latest.pdcSamples) + "smp (" + juce::String(pdcMs, 1) + "ms)";
        drawPill(538.0f, 126.0f, pdcTxt, kSky, false);

        // Legend on the right
        float lx = b.getRight() - 252.0f;
        auto drawLegend = [&](const juce::String& lbl, juce::Colour col, bool dashed)
        {
            if (dashed)
            {
                g.setColour(col);
                g.drawLine(lx, 15.0f, lx + 5.0f, 15.0f, 1.6f);
                g.drawLine(lx + 7.0f, 15.0f, lx + 12.0f, 15.0f, 1.6f);
            }
            else
            {
                g.setColour(col);
                g.fillRoundedRectangle(lx, 13.0f, 10.0f, 4.0f, 1.5f);
            }
            g.setFont(makeUiFont(8.5f, true));
            g.setColour(kTextMuted);
            g.drawText(lbl, juce::roundToInt(lx + 14.0f), 7, 46, 16, juce::Justification::centredLeft);
            lx += 62.0f;
        };

        drawLegend("IN", kAmber.withAlpha(0.85f), false);
        drawLegend("CLEAN", kCyan, false);
        drawLegend("NOISE", kGold, true);
        drawLegend("DELTA", kCoral.withAlpha(0.75f), false);

        g.setColour(kCardBorder.withAlpha(0.75f));
        g.drawHorizontalLine(29, 10.0f, b.getRight() - 10.0f);
    }

    // Spectrum Plot Area
    const juce::Rectangle<float> plot(36.0f, 36.0f, b.getWidth() - 48.0f, b.getHeight() - 56.0f);
    g.setColour(kBgObsidian.withAlpha(0.55f));
    g.fillRoundedRectangle(plot, 4.0f);

    // Frequency Gridlines
    constexpr std::array<float, 9> kGridHz { 30.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
    constexpr std::array<const char*, 9> kGridLabels { "30", "50", "100", "200", "500", "1k", "2k", "5k", "10k" };

    g.setFont(makeMonoFont(8.2f));
    for (size_t i = 0; i < kGridHz.size(); ++i)
    {
        const float gx = freqToX(kGridHz[i], plot);
        g.setColour(kCardBorder.withAlpha(0.42f));
        g.drawVerticalLine(juce::roundToInt(gx), plot.getY(), plot.getBottom());
        g.setColour(kTextDim);
        g.drawText(kGridLabels[i], juce::roundToInt(gx - 14.0f), juce::roundToInt(plot.getBottom() + 2.0f),
                   28, 13, juce::Justification::centred);
    }

    // dB Gridlines
    for (float db : { -12.0f, -24.0f, -48.0f, -72.0f })
    {
        const float gy = dbToY(db, plot);
        g.setColour(kCardBorder.withAlpha(0.38f));
        g.drawHorizontalLine(juce::roundToInt(gy), plot.getX(), plot.getRight());
        g.setColour(kTextDim);
        g.drawText(juce::String(static_cast<int>(db)), 4, juce::roundToInt(gy - 6.0f),
                   28, 12, juce::Justification::centredRight);
    }

    // Clip all curves to plot rect
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(plot.toNearestInt());

        // Stage 1 Rumble HPF shaded cutoff zone
        if (curPowerOn && curRumbleHz >= 20.0f)
        {
            const float rx = freqToX(curRumbleHz, plot);
            g.setGradientFill(juce::ColourGradient(kCoral.withAlpha(0.18f), plot.getX(), plot.getY(),
                                                   kCoral.withAlpha(0.03f), rx, plot.getY(), false));
            g.fillRect(plot.getX(), plot.getY(), std::max(0.0f, rx - plot.getX()), plot.getHeight());
            g.setColour(kCoral.withAlpha(0.65f));
            g.drawVerticalLine(juce::roundToInt(rx), plot.getY(), plot.getBottom());
        }

        // Stage 1 De-Hum harmonic notch markers
        if (curPowerOn && curDeHumMode > 0 && curDeHumAmt >= 0.5f)
        {
            const float baseHz = (curDeHumMode == 1) ? 50.0f : 60.0f;
            const float alpha = 0.22f + 0.45f * (curDeHumAmt * 0.01f);
            for (int h = 1; h <= curDeHumHarm; ++h)
            {
                const float hx = freqToX(baseHz * static_cast<float>(h), plot);
                g.setColour(kCoral.withAlpha(alpha));
                g.drawVerticalLine(juce::roundToInt(hx), plot.getY() + 2.0f, plot.getBottom() - 2.0f);
                g.fillEllipse(hx - 2.0f, plot.getY() + 3.0f, 4.0f, 4.0f);
            }
        }

        // Build Input, Output, Noise Floor, and Reduction Activity paths
        juce::Path inPath, outPath, noisePath, deltaFill, outFill;

        const float fMax = std::min(kMaxSpecHz, static_cast<float>(latest.sampleRate) * 0.495f);
        const float logRatio = std::log(fMax / kMinSpecHz);

        std::array<float, NClean::kSpecPoints> px {};
        std::array<float, NClean::kSpecPoints> pyIn {};
        std::array<float, NClean::kSpecPoints> pyOut {};
        std::array<float, NClean::kSpecPoints> pyNoise {};

        for (int i = 0; i < NClean::kSpecPoints; ++i)
        {
            const size_t ii = static_cast<size_t>(i);
            const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(NClean::kSpecPoints);
            const float hz = kMinSpecHz * std::exp(t * logRatio);
            px[ii]      = freqToX(hz, plot);
            pyIn[ii]    = dbToY(latest.inSpecDb[ii], plot);
            pyOut[ii]   = dbToY(latest.outSpecDb[ii], plot);
            pyNoise[ii] = dbToY(latest.noiseFloorDb[ii], plot);

            if (i == 0)
            {
                inPath.startNewSubPath(px[ii], pyIn[ii]);
                outPath.startNewSubPath(px[ii], pyOut[ii]);
                noisePath.startNewSubPath(px[ii], pyNoise[ii]);
                outFill.startNewSubPath(px[ii], plot.getBottom());
                outFill.lineTo(px[ii], pyOut[ii]);
                deltaFill.startNewSubPath(px[ii], pyIn[ii]);
            }
            else
            {
                inPath.lineTo(px[ii], pyIn[ii]);
                outPath.lineTo(px[ii], pyOut[ii]);
                noisePath.lineTo(px[ii], pyNoise[ii]);
                outFill.lineTo(px[ii], pyOut[ii]);
                deltaFill.lineTo(px[ii], pyIn[ii]);
            }
        }

        outFill.lineTo(px[NClean::kSpecPoints - 1], plot.getBottom());
        outFill.closeSubPath();

        // Complete Reduction Activity polygon (between Input top edge and Cleaned Output bottom edge)
        for (int i = NClean::kSpecPoints - 1; i >= 0; --i)
        {
            const size_t ii = static_cast<size_t>(i);
            deltaFill.lineTo(px[ii], std::max(pyIn[ii], pyOut[ii]));
        }
        deltaFill.closeSubPath();

        // Subtle emerald/cyan gradient under cleaned output
        g.setGradientFill(juce::ColourGradient(kCyan.withAlpha(0.16f), plot.getX(), plot.getY(),
                                               kEmerald.withAlpha(0.02f), plot.getX(), plot.getBottom(), false));
        g.fillPath(outFill);

        // Live Reduction Activity wash (coral/amber energy stripped from signal)
        if (curPowerOn && curListenMode != 3 && (curDenoiseRed > 0.1f || curDereverbAmt > 0.5f))
        {
            g.setGradientFill(juce::ColourGradient(kCoral.withAlpha(0.36f), plot.getX(), plot.getY(),
                                                   kAmber.withAlpha(0.14f), plot.getX(), plot.getBottom(), false));
            g.fillPath(deltaFill);
        }

        // Input Spectrum (amber/muted)
        g.setColour(kAmber.withAlpha(0.62f));
        g.strokePath(inPath, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Cleaned Output Spectrum (flagship glowing cyan/emerald)
        drawGlowingPath(g, outPath, curListenMode == 1 ? kAmber : kCyan, 2.0f, 0.24f);

        // Tracked / Learned Noise Floor Curve (dashed gold/coral)
        juce::Path dashedNoise;
        const float dashLens[2] { 5.0f, 4.0f };
        juce::PathStrokeType(1.4f).createDashedStroke(dashedNoise, noisePath, dashLens, 2);
        g.setColour((latest.isLearning ? kCoral : kGold).withAlpha(0.88f));
        g.fillPath(dashedNoise);

        // 5-Node Interactive Spectral Threshold Shaping Curve (120 / 500 / 1.5k / 4k / 10k Hz)
        {
            static constexpr std::array<float, NClean::kThreshBands> kNodeHz { 120.0f, 500.0f, 1500.0f, 4000.0f, 10000.0f };
            juce::Path curvePath;
            for (int n = 0; n < NClean::kThreshBands; ++n)
            {
                const float nx = freqToX(kNodeHz[static_cast<size_t>(n)], plot);
                const float ny = nodeOffsetToY(processor.getDsp().getBandThresholdOffsetDb(n), plot);
                if (n == 0) curvePath.startNewSubPath(nx, ny);
                else        curvePath.lineTo(nx, ny);
            }
            g.setColour(kEmerald.withAlpha(0.55f));
            g.strokePath(curvePath, juce::PathStrokeType(1.4f));

            for (int n = 0; n < NClean::kThreshBands; ++n)
            {
                const float offDb = processor.getDsp().getBandThresholdOffsetDb(n);
                const float nx = freqToX(kNodeHz[static_cast<size_t>(n)], plot);
                const float ny = nodeOffsetToY(offDb, plot);
                const bool hot = (n == draggedNode || n == hoveredNode || std::abs(offDb) > 0.25f);
                const float r = (n == draggedNode) ? 6.0f : (hot ? 5.0f : 3.8f);
                g.setColour(kBgObsidian);
                g.fillEllipse(nx - r, ny - r, r * 2.0f, r * 2.0f);
                g.setColour(hot ? kEmerald.brighter(0.2f) : kEmerald.withAlpha(0.65f));
                g.drawEllipse(nx - r, ny - r, r * 2.0f, r * 2.0f, 1.5f);
                if (n == draggedNode || n == hoveredNode)
                {
                    g.setFont(makeMonoFont(8.5f, true));
                    g.setColour(kEmerald.brighter(0.25f));
                    const juce::String lbl = (offDb >= 0.0f ? "+" : "") + juce::String(offDb, 1) + "dB";
                    g.drawText(lbl, juce::roundToInt(nx - 24.0f), juce::roundToInt(ny - 18.0f), 48, 12, juce::Justification::centred);
                }
            }
        }

        // Hover crosshair readout
        if (hovering && plot.contains(hoverPt))
        {
            g.setColour(kTextMuted.withAlpha(0.35f));
            g.drawVerticalLine(juce::roundToInt(hoverPt.x), plot.getY(), plot.getBottom());
            g.drawHorizontalLine(juce::roundToInt(hoverPt.y), plot.getX(), plot.getRight());

            const float hHz = xToFreq(hoverPt.x, plot);
            const float hDb = kMinSpecDb + ((plot.getBottom() - hoverPt.y) / std::max(1.0f, plot.getHeight())) * (kMaxSpecDb - kMinSpecDb);
            const juce::String tip = nbundle::fmtFreq(hHz) + "  |  " + juce::String(hDb, 1) + " dB";
            const float tw = 114.0f;
            const float tx = std::clamp(hoverPt.x + 8.0f, plot.getX() + 4.0f, plot.getRight() - tw - 4.0f);
            const float ty = std::clamp(hoverPt.y - 22.0f, plot.getY() + 4.0f, plot.getBottom() - 22.0f);
            const juce::Rectangle<float> tr(tx, ty, tw, 18.0f);
            g.setColour(kCardTop.withAlpha(0.92f));
            g.fillRoundedRectangle(tr, 3.5f);
            g.setColour(kGold.withAlpha(0.6f));
            g.drawRoundedRectangle(tr, 3.5f, 0.8f);
            g.setFont(makeMonoFont(9.0f, true));
            g.setColour(kTextMain);
            g.drawText(tip, tr, juce::Justification::centred);
        }
    }

    g.setColour(kCardBorder.withAlpha(0.85f));
    g.drawRoundedRectangle(plot, 4.0f, 0.9f);
}

//==============================================================================
// NCleanAudioProcessorEditor
//==============================================================================
NCleanAudioProcessorEditor::NCleanAudioProcessorEditor(NCleanAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header Controls
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    powerBtn.setTooltip("Master power bypass (smooth phase-aligned crossfade)");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NClean::params::kPower, powerBtn);
    addAndMakeVisible(powerBtn);

    prevPresetBtn.setTooltip("Previous preset");
    prevPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    addAndMakeVisible(prevPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
        {
            if (presetBrowser->isOpen())
                presetBrowser->close();
            else
                presetBrowser->open();
        }
    };
    addAndMakeVisible(presetDisplay);

    nextPresetBtn.setTooltip("Next preset");
    nextPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(1); };
    addAndMakeVisible(nextPresetBtn);

    savePresetBtn.setTooltip("Save current restoration settings & learned noise profile as user preset");
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.setTooltip("Compare Slot A");
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    addAndMakeVisible(slotABtn);

    copyABBtn.setTooltip("Copy active A/B slot to inactive slot");
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(copyABBtn);

    slotBBtn.setTooltip("Compare Slot B");
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    addAndMakeVisible(slotBBtn);

    undoBtn.setTooltip("Undo last parameter change");
    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);

    redoBtn.setTooltip("Redo last parameter change");
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(redoBtn);

    const std::array<const char*, NClean::params::kListenModeCount> listenAccents {
        "42c288", "f0a038", "e87b4a", "8b94a5"
    };
    const std::array<const char*, NClean::params::kListenModeCount> listenTips {
        "Audition cleaned restored signal",
        "Audition DIFF delta (exact removed hiss, hum, clicks & reverb)",
        "Audition spectral noise & reverb residual removed by Stage 3",
        "Latency-aligned raw input bypass"
    };
    for (int i = 0; i < NClean::params::kListenModeCount; ++i)
    {
        auto& b = listenBtns[static_cast<size_t>(i)];
        b.setButtonText(NClean::params::kListenModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", listenAccents[static_cast<size_t>(i)]);
        b.setTooltip(listenTips[static_cast<size_t>(i)]);
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NClean::params::kListenMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    scaleBtn.setTooltip("UI scale (75% - 150%)");
    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck OLED & MeterBridge
    oledDisplay = std::make_unique<SpectralRestorationOled>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    auto initKnob = [this](juce::Slider& s, const juce::String& accentHex, double defVal,
                           const juce::String& tip, bool bipolar = false, bool hero = false)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        if (hero)
            s.getProperties().set("hero", true);
        s.setTooltip(tip);
        s.onValueChange = [this] { repaint(); };
        addAndMakeVisible(s);
    };

    // Card 1: De-Hum & Rumble
    for (int i = 0; i < NClean::params::kDeHumModeCount; ++i)
    {
        auto& b = humModeBtns[static_cast<size_t>(i)];
        b.setButtonText(NClean::params::kDeHumModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", i == 0 ? "8b94a5" : "e87b4a");
        b.setTooltip("Select AC mains hum fundamental (OFF, 50 Hz EU, or 60 Hz US)");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NClean::params::kDeHumMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    initKnob(rumbleHzSlider, "e87b4a", 0.0, "Subsonic 24 dB/oct Butterworth high-pass filter (Off / 20 - 180 Hz)");
    initKnob(deHumAmtSlider, "e87b4a", 75.0, "Surgical notch comb depth for mains hum removal (0 - 100%)");
    initKnob(deHumHarmSlider, "f0a038", 5.0, "Number of harmonic notches (1 - 8x fundamental)");

    // Card 2: De-Click / De-Clip / De-Plosive
    clickTabBtn.getProperties().set("accent", "f0a038");
    clickTabBtn.onClick = [this] { setCard2Tab(false); };
    addAndMakeVisible(clickTabBtn);

    clipPlosTabBtn.getProperties().set("accent", "42c288");
    clipPlosTabBtn.onClick = [this] { setCard2Tab(true); };
    addAndMakeVisible(clipPlosTabBtn);

    initKnob(deClickAmtSlider, "f0a038", 0.0, "Zero-latency mouth click, lip smack & vinyl tick repair strength");
    initKnob(deClickSensSlider, "eab354", 55.0, "Impulse detector sensitivity (higher catches subtler mouth ticks)");

    auto initSubKnob = [this](juce::Slider& s, const juce::String& accentHex, double defVal, const juce::String& tip)
    {
        nbundle::configureRotary(s, accentHex, false, defVal);
        s.setTooltip(tip);
        s.onValueChange = [this] { repaint(); };
        addChildComponent(s);
    };
    initSubKnob(deClipAmtSlider,    "e87b4a",  0.0, "Cubic Hermite De-Clip peak reconstruction strength (0 - 100%)");
    initSubKnob(deClipThreshSlider, "f0a038", -0.3, "Clip ceiling threshold (-12 to 0 dBFS)");
    initSubKnob(dePlosiveAmtSlider, "42c288",  0.0, "Dynamic 20-165 Hz vocal air-blast De-Plosive suppressor");

    // Card 3: Spectral De-Noise
    learnNoiseBtn.getProperties().set("accent", "e87b4a");
    learnNoiseBtn.getProperties().set("solidOn", true);
    learnNoiseBtn.setTooltip("Toggle while playing a pure noise/room-tone section to capture exact noise floor profile");
    learnNoiseAtt = std::make_unique<ButtonAttachment>(apvts, NClean::params::kLearnNoise, learnNoiseBtn);
    learnNoiseBtn.onClick = [this]
    {
        if (learnNoiseBtn.getToggleState())
            nbundle::dsp::setParamPlain(processor.getState(), NClean::params::kDenoiseMode, 1.0f);
        refreshControlStates();
    };
    addAndMakeVisible(learnNoiseBtn);

    for (int i = 0; i < NClean::params::kDenoiseModeCount; ++i)
    {
        auto& b = denoiseModeBtns[static_cast<size_t>(i)];
        b.setButtonText(NClean::params::kDenoiseModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", i == 0 ? "42b8d4" : (i == 1 ? "eab354" : "42c288"));
        b.setTooltip(i == 0
            ? "Adaptive Minimum-Statistics tracking (auto-tracks HVAC & room hiss)"
            : (i == 1 ? "Use captured LEARN NOISE profile (persisted in DAW project state)"
                      : "Neural 22-band ERB GRU Voice Isolator (rejects non-stationary noise bursts)"));
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NClean::params::kDenoiseMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    initKnob(denoiseRedSlider, "eab354", 12.0, "Maximum spectral noise reduction ceiling (0 - 36 dB)", false, true);
    initKnob(denoiseThreshSlider, "eab354", 0.0, "Noise floor threshold offset (-18 to +18 dB)", true);
    initKnob(smoothnessSlider, "42b8d4", 50.0, "Time-frequency smoothing (eliminates musical noise artifacts)");

    // Card 4: De-Reverb & Voice Protect / Master Output
    initKnob(dereverbAmtSlider, "42b8d4", 0.0, "Late diffuse reverb tail suppression (protects direct onsets)");
    initKnob(dereverbTailSlider, "4ea8e8", 450.0, "Estimated room decay RT60 time constant (100 - 1500 ms)");
    initKnob(dereverbFocusSlider, "42b8d4", 50.0, "Focus de-reverb onto mid-high room reflections while preserving warmth");
    initKnob(voiceFocusSlider, "42c288", 35.0, "Spectral tone preservation: protects vocal presence & airy formants");
    initKnob(mixSlider, "eab354", 100.0, "Phase-aligned dry/wet parallel restoration mix");
    initKnob(outTrimSlider, "4ea8e8", 0.0, "Master output level trim (-12 to +12 dB)", true);

    // Bind APVTS slider attachments
    rumbleHzAtt      = std::make_unique<SliderAttachment>(apvts, NClean::params::kRumbleHz,         rumbleHzSlider);
    deHumAmtAtt      = std::make_unique<SliderAttachment>(apvts, NClean::params::kDeHumAmount,      deHumAmtSlider);
    deHumHarmAtt     = std::make_unique<SliderAttachment>(apvts, NClean::params::kDeHumHarmonics,   deHumHarmSlider);
    deClickAmtAtt    = std::make_unique<SliderAttachment>(apvts, NClean::params::kDeClickAmount,    deClickAmtSlider);
    deClickSensAtt   = std::make_unique<SliderAttachment>(apvts, NClean::params::kDeClickSens,      deClickSensSlider);
    deClipAmtAtt     = std::make_unique<SliderAttachment>(apvts, NClean::params::kDeClipAmount,     deClipAmtSlider);
    deClipThreshAtt  = std::make_unique<SliderAttachment>(apvts, NClean::params::kDeClipThresh,     deClipThreshSlider);
    dePlosiveAmtAtt  = std::make_unique<SliderAttachment>(apvts, NClean::params::kDePlosiveAmount,  dePlosiveAmtSlider);
    denoiseRedAtt    = std::make_unique<SliderAttachment>(apvts, NClean::params::kDenoiseReduction, denoiseRedSlider);
    denoiseThreshAtt = std::make_unique<SliderAttachment>(apvts, NClean::params::kDenoiseThresh,    denoiseThreshSlider);
    smoothnessAtt    = std::make_unique<SliderAttachment>(apvts, NClean::params::kSmoothness,       smoothnessSlider);
    dereverbAmtAtt   = std::make_unique<SliderAttachment>(apvts, NClean::params::kDereverbAmount,   dereverbAmtSlider);
    dereverbTailAtt  = std::make_unique<SliderAttachment>(apvts, NClean::params::kDereverbTailMs,   dereverbTailSlider);
    dereverbFocusAtt = std::make_unique<SliderAttachment>(apvts, NClean::params::kDereverbFocus,    dereverbFocusSlider);
    voiceFocusAtt    = std::make_unique<SliderAttachment>(apvts, NClean::params::kVoiceFocus,       voiceFocusSlider);
    mixAtt           = std::make_unique<SliderAttachment>(apvts, NClean::params::kMix,              mixSlider);
    outTrimAtt       = std::make_unique<SliderAttachment>(apvts, NClean::params::kOutTrimDb,        outTrimSlider);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nClean";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& pr = NClean::presets::kFactoryPresets[static_cast<size_t>(i)];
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
        refreshControlStates();
        if (presetBrowser) presetBrowser->refresh();
    };
    adapter.importPreset = [this](const juce::File& file, juce::String& statusOut) -> bool
    {
        auto dst = getUserPresetDir().getChildFile(file.getFileName());
        if (file.copyFileTo(dst) && processor.loadPresetFromFile(dst))
        {
            currentUserPresetPath = dst.getFullPathName();
            statusOut = "Imported " + dst.getFileNameWithoutExtension();
            return true;
        }
        statusOut = "Import failed";
        return false;
    };
    adapter.deletePreset = [this](const nbundle::PresetEntry& e, juce::String& statusOut) -> bool
    {
        if (e.isUser && e.file.existsAsFile() && e.file.deleteFile())
        {
            if (currentUserPresetPath == e.file.getFullPathName())
                currentUserPresetPath.clear();
            statusOut = "Deleted " + e.name;
            return true;
        }
        statusOut = "Cannot delete preset";
        return false;
    };
    adapter.renamePreset = [this](const nbundle::PresetEntry& e, const juce::String& newName, juce::String& statusOut) -> bool
    {
        if (!e.isUser || !e.file.existsAsFile())
        {
            statusOut = "Only user presets can be renamed";
            return false;
        }
        auto cleanName = juce::File::createLegalFileName(newName.trim());
        if (cleanName.isEmpty())
        {
            statusOut = "Invalid preset name";
            return false;
        }
        auto target = e.file.getSiblingFile(cleanName + ".xml");
        if (target.exists())
        {
            statusOut = "A preset with that name already exists";
            return false;
        }
        if (e.file.moveFileTo(target))
        {
            if (currentUserPresetPath == e.file.getFullPathName())
                currentUserPresetPath = target.getFullPathName();
            statusOut = "Renamed to " + cleanName;
            return true;
        }
        statusOut = "Rename failed";
        return false;
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this] { updatePresetDisplay(); refreshControlStates(); };
    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    const float savedScale = nbundle::loadSavedUiScale("nClean", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseW, kBaseH);
    applyUiScale(scaleIndex, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NCleanAudioProcessorEditor::~NCleanAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NCleanAudioProcessorEditor::getUserPresetDir()
{
    auto dir = nbundle::getCanonicalUserPresetsDir("nClean");
    dir.createDirectory();
    return dir;
}

void NCleanAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    if (persist)
        nbundle::saveUiScale("nClean", s);
}

void NCleanAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nClean Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NCleanAudioProcessorEditor> safeThis(this);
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
                    if (safeThis->presetBrowser)
                        safeThis->presetBrowser->refresh();
                }
            }
        });
}

void NCleanAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NCleanAudioProcessorEditor::setCard2Tab(bool showClipPlos)
{
    showClipPlosiveTab = showClipPlos;

    deClickAmtSlider.setVisible(!showClipPlosiveTab);
    deClickSensSlider.setVisible(!showClipPlosiveTab);

    deClipAmtSlider.setVisible(showClipPlosiveTab);
    deClipThreshSlider.setVisible(showClipPlosiveTab);
    dePlosiveAmtSlider.setVisible(showClipPlosiveTab);

    refreshControlStates();
    repaint(cardClickRect);
}

void NCleanAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();

    const int listenMode = nbundle::dsp::loadInt(apvts, NClean::params::kListenMode, 0);
    for (int i = 0; i < NClean::params::kListenModeCount; ++i)
        listenBtns[static_cast<size_t>(i)].setToggleState(i == listenMode, juce::dontSendNotification);

    const int humMode = nbundle::dsp::loadInt(apvts, NClean::params::kDeHumMode, 0);
    for (int i = 0; i < NClean::params::kDeHumModeCount; ++i)
        humModeBtns[static_cast<size_t>(i)].setToggleState(i == humMode, juce::dontSendNotification);

    const bool humOn = (humMode > 0);
    deHumAmtSlider.setEnabled(humOn);
    deHumHarmSlider.setEnabled(humOn);

    const int dnMode = nbundle::dsp::loadInt(apvts, NClean::params::kDenoiseMode, 0);
    for (int i = 0; i < NClean::params::kDenoiseModeCount; ++i)
        denoiseModeBtns[static_cast<size_t>(i)].setToggleState(i == dnMode, juce::dontSendNotification);

    const bool learning = nbundle::dsp::loadBool(apvts, NClean::params::kLearnNoise, false);
    learnNoiseBtn.setButtonText(learning ? "LEARNING..." : (currentMeters.hasLearnedProfile ? "RE-LEARN NOISE" : "LEARN NOISE"));

    clickTabBtn.setToggleState(!showClipPlosiveTab, juce::dontSendNotification);
    clipPlosTabBtn.setToggleState(showClipPlosiveTab, juce::dontSendNotification);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NCleanAudioProcessorEditor::timerCallback()
{
    auto& apvts = processor.getState();
    currentMeters = processor.getDsp().getMeterSnapshot();

    const bool powerOn       = nbundle::dsp::loadBool(apvts, NClean::params::kPower, true);
    const int listenMode     = nbundle::dsp::loadInt(apvts, NClean::params::kListenMode, 0);
    const float rumbleHz     = nbundle::dsp::loadFloat(apvts, NClean::params::kRumbleHz, 0.0f);
    const int deHumMode      = nbundle::dsp::loadInt(apvts, NClean::params::kDeHumMode, 0);
    const float deHumAmt     = nbundle::dsp::loadFloat(apvts, NClean::params::kDeHumAmount, 75.0f);
    const int deHumHarm      = nbundle::dsp::loadInt(apvts, NClean::params::kDeHumHarmonics, 5);
    const int denoiseMode    = nbundle::dsp::loadInt(apvts, NClean::params::kDenoiseMode, 0);
    const float denoiseRed   = nbundle::dsp::loadFloat(apvts, NClean::params::kDenoiseReduction, 12.0f);
    const float dereverbAmt  = nbundle::dsp::loadFloat(apvts, NClean::params::kDereverbAmount, 0.0f);

    if (oledDisplay)
    {
        oledDisplay->updateData(currentMeters, rumbleHz, deHumMode, deHumAmt, deHumHarm,
                                denoiseMode, denoiseRed, dereverbAmt, listenMode, powerOn);
    }

    meterBridge.setLevels(currentMeters.inPeakDbL, currentMeters.inPeakDbR,
                          currentMeters.outPeakDbL, currentMeters.outPeakDbR,
                          (powerOn && listenMode != 3) ? currentMeters.avgReductionDb : 0.0f,
                          true);

    refreshControlStates();
    repaint(cardClickRect);
}

void NCleanAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Unified 46 px Header Surface
    g.setGradientFill(juce::ColourGradient(kBgHeader.brighter(0.05f), 0.0f, 0.0f,
                                           kBgHeader.darker(0.06f), 0.0f, 46.0f, false));
    g.fillRect(0, 0, kBaseW, 46);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(45, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 12, 4, 138, 38 }, "nClean", "AUDIO RESTORATION");

    // 4 Clean Flagship Module Cards
    nbundle::drawCard(g, cardHumRect,      "DE-HUM & RUMBLE",            kCoral);
    nbundle::drawCard(g, cardClickRect,    showClipPlosiveTab ? "DE-CLIP & PLOSIVE" : "DE-CLICK",
                      showClipPlosiveTab ? kEmerald : kAmber);
    nbundle::drawCard(g, cardDenoiseRect,  "SPECTRAL DE-NOISE",          kGold);
    nbundle::drawCard(g, cardDereverbRect, "DE-REVERB & VOICE PROTECT",  kCyan);

    // Tabular Knob Readouts
    const double rumbleVal = rumbleHzSlider.getValue();
    nbundle::drawKnobReadout(g, rumbleHzSlider,  "RUMBLE HPF",
                             rumbleVal < 20.0 ? "OFF" : nbundle::fmtFreq(rumbleVal));
    nbundle::drawKnobReadout(g, deHumAmtSlider,  "HUM DEPTH",  nbundle::fmtPct(deHumAmtSlider.getValue()));
    nbundle::drawKnobReadout(g, deHumHarmSlider, "HARMONICS",  juce::String(static_cast<int>(std::round(deHumHarmSlider.getValue()))) + "x");

    if (showClipPlosiveTab)
    {
        nbundle::drawKnobReadout(g, deClipAmtSlider,    "DE-CLIP",   nbundle::fmtPct(deClipAmtSlider.getValue()));
        nbundle::drawKnobReadout(g, deClipThreshSlider, "CLIP THR",  nbundle::fmtDb(deClipThreshSlider.getValue(), false));
        nbundle::drawKnobReadout(g, dePlosiveAmtSlider, "DE-PLOS",   nbundle::fmtPct(dePlosiveAmtSlider.getValue()));
    }
    else
    {
        nbundle::drawKnobReadout(g, deClickAmtSlider,  "AMOUNT",      nbundle::fmtPct(deClickAmtSlider.getValue()));
        nbundle::drawKnobReadout(g, deClickSensSlider, "SENSITIVITY", nbundle::fmtPct(deClickSensSlider.getValue()));
    }

    nbundle::drawKnobReadout(g, denoiseRedSlider,    "REDUCTION", juce::String(denoiseRedSlider.getValue(), 1) + " dB");
    nbundle::drawKnobReadout(g, denoiseThreshSlider, "THRESHOLD", nbundle::fmtDb(denoiseThreshSlider.getValue(), true));
    nbundle::drawKnobReadout(g, smoothnessSlider,    "SMOOTH",    nbundle::fmtPct(smoothnessSlider.getValue()));

    nbundle::drawKnobReadout(g, dereverbAmtSlider,   "DE-REVERB", nbundle::fmtPct(dereverbAmtSlider.getValue()));
    nbundle::drawKnobReadout(g, dereverbTailSlider,  "TAIL TIME", nbundle::fmtMs(dereverbTailSlider.getValue()));
    nbundle::drawKnobReadout(g, dereverbFocusSlider, "FOCUS",     nbundle::fmtPct(dereverbFocusSlider.getValue()));
    nbundle::drawKnobReadout(g, voiceFocusSlider,    "VOICE AIR", nbundle::fmtPct(voiceFocusSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,           "MIX",       nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outTrimSlider,       "OUTPUT",    nbundle::fmtDb(outTrimSlider.getValue(), true));
}

void NCleanAudioProcessorEditor::resized()
{
    // 1) Header Bar (46 px)
    powerBtn.setBounds(154, 10, 28, 26);
    prevPresetBtn.setBounds(188, 10, 24, 26);
    presetDisplay.setBounds(216, 10, 248, 26);
    nextPresetBtn.setBounds(468, 10, 24, 26);
    savePresetBtn.setBounds(496, 10, 46, 26);

    slotABtn.setBounds(550, 10, 24, 26);
    copyABBtn.setBounds(576, 10, 22, 26);
    slotBBtn.setBounds(600, 10, 24, 26);

    undoBtn.setBounds(632, 10, 46, 26);
    redoBtn.setBounds(682, 10, 46, 26);

    // Listen Mode Segmented Strip: CLEAN | DIFF | NOISE | BYP
    listenBtns[0].setBounds(740, 10, 52, 26);
    listenBtns[1].setBounds(794, 10, 46, 26);
    listenBtns[2].setBounds(842, 10, 54, 26);
    listenBtns[3].setBounds(898, 10, 42, 26);

    scaleBtn.setBounds(950, 10, 78, 26);

    // 2) Main Deck: OLED + MeterBridge
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 936, 236);

    meterBridge.setBounds(958, 56, 70, 532);

    // 3) Lower Deck: 4 Clean Module Cards (y = 304, h = 284, total width = 936)
    constexpr int cardY = 304;
    constexpr int cardH = 284;
    cardHumRect      = { 12,  cardY, 208, cardH };
    cardClickRect    = { 230, cardY, 176, cardH };
    cardDenoiseRect  = { 416, cardY, 278, cardH };
    cardDereverbRect = { 704, cardY, 244, cardH };

    // Card 1: DE-HUM & RUMBLE (208 x 284)
    {
        const int bx = cardHumRect.getX() + 12;
        const int bw = (cardHumRect.getWidth() - 24 - 8) / 3;
        for (int i = 0; i < NClean::params::kDeHumModeCount; ++i)
            humModeBtns[static_cast<size_t>(i)].setBounds(bx + i * (bw + 4), cardY + 34, bw, 24);

        const int cx = cardHumRect.getCentreX();
        rumbleHzSlider.setBounds(cx - 32, cardY + 86, 64, 64);
        deHumAmtSlider.setBounds(cardHumRect.getX() + 26, cardY + 188, 60, 60);
        deHumHarmSlider.setBounds(cardHumRect.getRight() - 86, cardY + 188, 60, 60);
    }

    // Card 2: DE-CLICK / DE-CLIP / DE-PLOSIVE (176 x 284)
    {
        const int x0 = cardClickRect.getX() + 12;
        const int tw = (cardClickRect.getWidth() - 28) / 2;
        clickTabBtn.setBounds(x0, cardY + 32, tw, 22);
        clipPlosTabBtn.setBounds(x0 + tw + 4, cardY + 32, tw, 22);

        const int cx = cardClickRect.getCentreX();
        deClickAmtSlider.setBounds(cx - 36, cardY + 84, 72, 72);
        deClickSensSlider.setBounds(cx - 30, cardY + 188, 60, 60);

        deClipAmtSlider.setBounds(cardClickRect.getX() + 18, cardY + 86, 58, 58);
        deClipThreshSlider.setBounds(cardClickRect.getRight() - 76, cardY + 86, 58, 58);
        dePlosiveAmtSlider.setBounds(cx - 32, cardY + 186, 64, 64);
    }

    // Card 3: SPECTRAL DE-NOISE (278 x 284)
    {
        const int x0 = cardDenoiseRect.getX() + 12;
        const int wInner = cardDenoiseRect.getWidth() - 24;
        learnNoiseBtn.setBounds(x0, cardY + 32, wInner, 26);

        constexpr int gap = 4;
        const int mw = (wInner - gap * (NClean::params::kDenoiseModeCount - 1)) / NClean::params::kDenoiseModeCount;
        for (int i = 0; i < NClean::params::kDenoiseModeCount; ++i)
            denoiseModeBtns[static_cast<size_t>(i)].setBounds(x0 + i * (mw + gap), cardY + 64, mw, 22);

        // Hero Reduction knob centered in left/middle + Threshold & Smooth stacked/paired cleanly
        denoiseRedSlider.setBounds(x0 + 18, cardY + 126, 98, 98);
        denoiseThreshSlider.setBounds(cardDenoiseRect.getRight() - 102, cardY + 112, 60, 60);
        smoothnessSlider.setBounds(cardDenoiseRect.getRight() - 102, cardY + 196, 60, 60);
    }

    // Card 4: DE-REVERB & VOICE PROTECT (244 x 284)
    {
        const int x0 = cardDereverbRect.getX() + 10;
        const int colW = (cardDereverbRect.getWidth() - 20) / 3;
        auto placeCell = [&](juce::Slider& s, int col, int rowY)
        {
            const int cellCx = x0 + col * colW + colW / 2;
            s.setBounds(cellCx - 29, rowY, 58, 58);
        };

        placeCell(dereverbAmtSlider,   0, cardY + 58);
        placeCell(dereverbTailSlider,  1, cardY + 58);
        placeCell(dereverbFocusSlider, 2, cardY + 58);

        placeCell(voiceFocusSlider,    0, cardY + 178);
        placeCell(mixSlider,           1, cardY + 178);
        placeCell(outTrimSlider,       2, cardY + 178);
    }

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds());
}

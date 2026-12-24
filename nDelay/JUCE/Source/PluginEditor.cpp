#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1080;
constexpr int kBaseHeight = 672;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

juce::String fmtHzRate(double hz)
{
    if (hz >= 100.0)
        return juce::String(hz, 0) + " Hz";
    return juce::String(hz, hz < 1.0 ? 2 : 1) + " Hz";
}

juce::String fmtOffsetPct(double pct)
{
    if (std::abs(pct) < 0.05)
        return "0.0%";
    const juce::String prefix = (pct > 0.0) ? "+" : "";
    return prefix + juce::String(pct, 1) + "%";
}

juce::String fmtPan(double pct)
{
    const int p = static_cast<int>(std::lround(pct));
    if (std::abs(p) <= 1) return "C";
    return (p < 0 ? "L" : "R") + juce::String(std::abs(p));
}

juce::String fmtSemitones(double st)
{
    if (std::abs(st) < 0.05) return "0.0 st";
    return (st > 0.0 ? "+" : "") + juce::String(st, 1) + " st";
}

juce::String fmtCents(double ct)
{
    const int c = static_cast<int>(std::lround(ct));
    if (c == 0) return "0 ct";
    return (c > 0 ? "+" : "") + juce::String(c) + " ct";
}

void configureLinearMiniSlider(juce::Slider& s, const char* accentHex, double defaultVal)
{
    s.setSliderStyle(juce::Slider::LinearHorizontal);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setDoubleClickReturnValue(true, defaultVal);
    s.getProperties().set("accent", accentHex);
}
} // namespace

// ============================================================================
// Recessed OLED Delay Tap, Filter Response, Ducking & Looper Waveform Visualizer
// ============================================================================
DelayOledDisplay::DelayOledDisplay(NDelayAudioProcessor& proc)
    : processor(proc)
{
}

juce::Rectangle<float> DelayOledDisplay::getMainPlotRect() const noexcept
{
    const auto bounds = getLocalBounds().toFloat();
    return { bounds.getX() + 14.0f, bounds.getY() + 34.0f,
             bounds.getWidth() - 252.0f, bounds.getHeight() - 56.0f };
}

void DelayOledDisplay::updateData(const NDelay::MeterSnapshot& meters)
{
    snap = meters;
    processor.getDsp().copyLoopWaveform(loopWaveform);
    animPhase += 0.09f;
    if (animPhase > juce::MathConstants<float>::twoPi)
        animPhase -= juce::MathConstants<float>::twoPi;

    smoothDuckGr = smoothDuckGr * 0.72f + snap.duckGrDb * 0.28f;
    smoothWetL   = smoothWetL   * 0.65f + snap.wetLevelL * 0.35f;
    smoothWetR   = smoothWetR   * 0.65f + snap.wetLevelR * 0.35f;
    repaint();
}

void DelayOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    if (!snap.freezeActive && !snap.loopCaptured)
        return;

    const auto plot = getMainPlotRect();
    if (!plot.contains(e.position))
        return;

    // Shift+Drag exports the trimmed loop to a temp WAV and starts an external DAW drag-and-drop!
    if (e.mods.isShiftDown() && snap.loopCaptured)
    {
        auto tmpFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("nDelay_Loop_Trimmed.wav");
        if (processor.saveLoopToWav(tmpFile, true))
            juce::DragAndDropContainer::performExternalDragDropOfFiles({ tmpFile.getFullPathName() }, false);
        return;
    }

    const float startX = plot.getX() + snap.loopTrimStart * plot.getWidth();
    const float endX   = plot.getX() + snap.loopTrimEnd   * plot.getWidth();
    const float dS = std::abs(e.position.x - startX);
    const float dE = std::abs(e.position.x - endX);

    if (dS <= 14.0f || dE <= 14.0f)
    {
        dragHandle = (dS <= dE) ? 1 : 2;
        const char* paramId = (dragHandle == 1) ? NDelay::params::loopTrimStart : NDelay::params::loopTrimEnd;
        activeTrimParam = processor.getState().getParameter(paramId);
        if (activeTrimParam != nullptr)
            activeTrimParam->beginChangeGesture();
    }
    else
    {
        dragHandle = 0;
        activeTrimParam = nullptr;
    }
}

void DelayOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (dragHandle == 0 || activeTrimParam == nullptr)
        return;

    const auto plot = getMainPlotRect();
    const float norm = juce::jlimit(0.0f, 1.0f, (e.position.x - plot.getX()) / std::max(1.0f, plot.getWidth()));

    if (dragHandle == 1)
    {
        const float maxS = std::min(0.95f, snap.loopTrimEnd - 0.03f);
        activeTrimParam->setValueNotifyingHost(activeTrimParam->convertTo0to1(juce::jlimit(0.0f, maxS, norm)));
    }
    else if (dragHandle == 2)
    {
        const float minE = std::max(0.05f, snap.loopTrimStart + 0.03f);
        activeTrimParam->setValueNotifyingHost(activeTrimParam->convertTo0to1(juce::jlimit(minE, 1.0f, norm)));
    }
    repaint();
}

void DelayOledDisplay::mouseUp(const juce::MouseEvent&)
{
    if (dragHandle == 0)
        return;

    auto& st = processor.getState();
    if (dragHandle == 1 && activeTrimParam != nullptr)
    {
        const float cur = nbundle::dsp::loadFloat(st, NDelay::params::loopTrimStart, 0.0f);
        const float snapped = processor.getDsp().snapTrimToZeroCrossing(cur);
        const float clamped = juce::jlimit(0.0f, std::min(0.95f, snap.loopTrimEnd - 0.03f), snapped);
        activeTrimParam->setValueNotifyingHost(activeTrimParam->convertTo0to1(clamped));
    }
    else if (dragHandle == 2 && activeTrimParam != nullptr)
    {
        const float cur = nbundle::dsp::loadFloat(st, NDelay::params::loopTrimEnd, 1.0f);
        const float snapped = processor.getDsp().snapTrimToZeroCrossing(cur);
        const float clamped = juce::jlimit(std::max(0.05f, snap.loopTrimStart + 0.03f), 1.0f, snapped);
        activeTrimParam->setValueNotifyingHost(activeTrimParam->convertTo0to1(clamped));
    }
    if (activeTrimParam != nullptr)
    {
        activeTrimParam->endChangeGesture();
        activeTrimParam = nullptr;
    }
    dragHandle = 0;
    repaint();
}

void DelayOledDisplay::ensureFilterCurveCurrent() const noexcept
{
    const int multIdx = juce::jlimit(0, NDelay::params::kMultCount - 1, snap.multiplyIdx);
    if (std::abs(snap.hpfHz - cachedHpfHz) < 0.25f
        && std::abs(snap.lpfHz - cachedLpfHz) < 0.5f
        && std::abs(snap.filterQ - cachedFilterQ) < 0.01f
        && snap.mode == cachedMode
        && multIdx == cachedMultIdx)
    {
        return;
    }

    constexpr double visSr = 48000.0;
    const double visQ = juce::jlimit(0.5, 4.5, static_cast<double>(snap.filterQ));

    if (snap.hpfHz > 20.5f) cachedHpBq.setHighpass(visSr, snap.hpfHz, visQ);
    else                    cachedHpBq.setUnity();

    if (snap.lpfHz < 19950.0f) cachedLpBq.setLowpass(visSr, snap.lpfHz, visQ);
    else                       cachedLpBq.setUnity();

    if (snap.mode == NDelay::params::kModeTape)      cachedModeBq.setLowpass(visSr, 10200.0, 0.82);
    else if (snap.mode == NDelay::params::kModeBbd)  cachedModeBq.setLowpass(visSr, 4800.0, 0.95);
    else                                             cachedModeBq.setUnity();

    if (multIdx > 0)
        cachedMultBq.setLowpass(visSr, NDelay::params::kMultiplyBandwidthHz[static_cast<size_t>(multIdx)], 0.78);
    else
        cachedMultBq.setUnity();

    cachedHpfHz = snap.hpfHz;
    cachedLpfHz = snap.lpfHz;
    cachedFilterQ = snap.filterQ;
    cachedMode = snap.mode;
    cachedMultIdx = multIdx;
}

void DelayOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED well
    drawOledFrame(g, bounds, snap.freezeActive ? kCyan : kGold, 8.0f);

    // Header strip inside OLED
    const auto headerArea = bounds.reduced(14.0f, 8.0f).removeFromTop(18.0f);
    const int modeIdx = juce::jlimit(0, NDelay::params::kModeCount - 1, snap.mode);
    const int algoIdx = juce::jlimit(0, NDelay::params::kAlgoCount - 1, snap.routingAlgo);
    const int multIdx = juce::jlimit(0, NDelay::params::kMultCount - 1, snap.multiplyIdx);
    const juce::String modeStr = NDelay::params::kModeNames[static_cast<size_t>(modeIdx)];

    const juce::String sep = juce::String::fromUTF8("  \xE2\x80\xA2  ");
    juce::String modeLabel = modeStr;
    if (algoIdx != NDelay::params::kAlgoParallel)
        modeLabel += " / " + juce::String(NDelay::params::kRoutingAlgoNames[static_cast<size_t>(algoIdx)]);
    else if (snap.pingPongActive && modeIdx != NDelay::params::kModePingPong)
        modeLabel += " + PP";
    if (multIdx > 0)
        modeLabel += " [" + juce::String(NDelay::params::kMultiplyNames[static_cast<size_t>(multIdx)]) + "]";
    if (snap.msModeActive)
        modeLabel += " [M/S]";

    juce::String statusText = modeLabel + sep
                            + (snap.msModeActive ? "M: " : "L: ") + nbundle::fmtMs(snap.effectiveTimeLMs)
                            + (snap.msModeActive ? "  S: " : "  R: ") + nbundle::fmtMs(snap.effectiveTimeRMs)
                            + sep + "FB: " + nbundle::fmtPct(snap.feedbackPct);
    if (std::abs(snap.feedbackRPct - snap.feedbackPct) > 0.5f)
        statusText += "/" + nbundle::fmtPct(snap.feedbackRPct);
    if (snap.primeActive)
        statusText += sep + "PRIME";
    if (snap.cleanFirstTap)
        statusText += sep + "CLEAN 1ST";
    if (std::abs(snap.delayAdjust - 1.0f) > 0.006f)
        statusText += sep + "ADJ " + juce::String(snap.delayAdjust, 2) + "x";
    if (snap.syncActive)
        statusText += sep + juce::String(static_cast<int>(std::round(snap.bpm))) + " BPM";
    if (snap.liveRevActive)
        statusText += sep + "LIVE REV";
    if (snap.sendShape != NDelay::params::kSendFull)
        statusText += sep + juce::String(NDelay::params::kSendShapeNames[static_cast<size_t>(juce::jlimit(0, NDelay::params::kSendCount - 1, snap.sendShape))]);
    if (snap.brakeActive)
        statusText += sep + "BRAKE";
    if (snap.throwModeActive)
        statusText += sep + (snap.throwHoldActive ? "THROW: OPEN" : "THROW: ARMED");
    if (snap.freezeActive)
        statusText += sep + (snap.loopMuted ? "LOOP MUTE/OVD" : "FROZEN LOOP");

    g.setFont(makeMonoFont(9.5f, true));
    g.setColour(snap.freezeActive ? kCyan : kGold);
    g.drawFittedText(statusText, headerArea.withTrimmedRight(235.0f).toNearestInt(),
                     juce::Justification::centredLeft, 1, 0.82f);

    // Feedback Filter Response Mini-Graph (right side of OLED)
    const auto filterBox = juce::Rectangle<float>(bounds.getRight() - 224.0f, bounds.getY() + 10.0f, 210.0f, 114.0f);
    {
        g.setColour(juce::Colour(0xff10141c));
        g.fillRoundedRectangle(filterBox, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(filterBox, 5.0f, 0.9f);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(snap.cleanFirstTap ? "FB FILTER (LOOP)" : "FEEDBACK FILTER",
                   filterBox.getX() + 8.0f, filterBox.getY() + 4.0f, 110.0f, 12.0f, juce::Justification::left);

        g.setColour(kGold.withAlpha(0.9f));
        g.drawText(nbundle::fmtFreq(snap.hpfHz) + " - " + nbundle::fmtFreq(snap.lpfHz),
                   filterBox.getRight() - 102.0f, filterBox.getY() + 4.0f, 94.0f, 12.0f, juce::Justification::right);

        const auto fPlot = filterBox.reduced(8.0f, 6.0f).withTrimmedTop(14.0f).withTrimmedBottom(12.0f);

        g.setColour(juce::Colour(0xff1c2230));
        g.drawHorizontalLine(juce::roundToInt(fPlot.getY() + fPlot.getHeight() * 0.25f), fPlot.getX(), fPlot.getRight());
        g.drawHorizontalLine(juce::roundToInt(fPlot.getY() + fPlot.getHeight() * 0.65f), fPlot.getX(), fPlot.getRight());

        ensureFilterCurveCurrent();
        constexpr double visSr = 48000.0;

        juce::Path respPath, fillPath;
        constexpr int pts = 64;
        const double logMin = std::log10(20.0);
        const double logMax = std::log10(20000.0);

        for (int i = 0; i <= pts; ++i)
        {
            const double norm = static_cast<double>(i) / static_cast<double>(pts);
            const double freq = std::pow(10.0, logMin + norm * (logMax - logMin));
            const double mag  = cachedHpBq.magnitudeAt(freq, visSr)
                              * cachedLpBq.magnitudeAt(freq, visSr)
                              * cachedModeBq.magnitudeAt(freq, visSr)
                              * cachedMultBq.magnitudeAt(freq, visSr);
            const double db   = juce::jlimit(-24.0, 4.0, 20.0 * std::log10(std::max(1.0e-5, mag)));
            const float x     = fPlot.getX() + static_cast<float>(norm) * fPlot.getWidth();
            const float yNorm = static_cast<float>((4.0 - db) / 28.0);
            const float y     = fPlot.getY() + yNorm * fPlot.getHeight();

            if (i == 0)
            {
                respPath.startNewSubPath(x, y);
                fillPath.startNewSubPath(x, fPlot.getBottom());
                fillPath.lineTo(x, y);
            }
            else
            {
                respPath.lineTo(x, y);
                fillPath.lineTo(x, y);
            }
        }
        fillPath.lineTo(fPlot.getRight(), fPlot.getBottom());
        fillPath.closeSubPath();

        g.setColour(kGold.withAlpha(0.16f));
        g.fillPath(fillPath);
        drawGlowingPath(g, respPath, kGold.withAlpha(0.94f), 1.6f, 0.22f);

        g.setFont(juce::Font(juce::FontOptions(7.5f)));
        g.setColour(kTextDim);
        g.drawText("20",  juce::roundToInt(fPlot.getX()), juce::roundToInt(fPlot.getBottom() + 1.0f), 20, 10, juce::Justification::left);
        g.drawText("1k",  juce::roundToInt(fPlot.getCentreX() - 12.0f), juce::roundToInt(fPlot.getBottom() + 1.0f), 24, 10, juce::Justification::centred);
        g.drawText("20k", juce::roundToInt(fPlot.getRight() - 24.0f), juce::roundToInt(fPlot.getBottom() + 1.0f), 24, 10, juce::Justification::right);
    }

    // Live Ducking Bar Panel (below filter box on right side of OLED)
    const auto duckBox = juce::Rectangle<float>(bounds.getRight() - 224.0f, filterBox.getBottom() + 8.0f, 210.0f, 52.0f);
    {
        g.setColour(juce::Colour(0xff10141c));
        g.fillRoundedRectangle(duckBox, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(duckBox, 5.0f, 0.9f);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        const juce::String duckLbl = (snap.extScActive && snap.extScMode == NDelay::params::kExtScAuxIn)
                                   ? "DUCK GR (SC=AUX)"
                                   : (snap.extScActive ? "DUCKING GR (EXT)" : "DUCKING GR");
        g.drawText(duckLbl, duckBox.getX() + 8.0f, duckBox.getY() + 6.0f, 126.0f, 12.0f, juce::Justification::left);

        g.setColour(smoothDuckGr > 0.2f ? kAmber : kTextMuted);
        g.drawText("-" + juce::String(smoothDuckGr, 1) + " dB",
                   duckBox.getRight() - 68.0f, duckBox.getY() + 6.0f, 60.0f, 12.0f, juce::Justification::right);

        const auto barBg = juce::Rectangle<float>(duckBox.getX() + 8.0f, duckBox.getY() + 24.0f, duckBox.getWidth() - 16.0f, 14.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(barBg, 3.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(barBg, 3.0f, 0.7f);

        const float normGr = juce::jlimit(0.0f, 1.0f, smoothDuckGr / 24.0f);
        if (normGr > 0.005f)
        {
            auto fill = barBg.reduced(1.5f);
            fill.setWidth(fill.getWidth() * normGr);
            juce::ColourGradient grad(kGold, fill.getX(), fill.getY(), kCoral, fill.getRight(), fill.getY(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(fill, 2.0f);
        }
    }

    // Main Plot Area: Looper Waveform with draggable Trim handles when Frozen, otherwise Echo Tap Plot
    const auto plot = getMainPlotRect();
    const float midY  = plot.getCentreY();
    const float halfH = plot.getHeight() * 0.44f;

    if (snap.freezeActive && snap.loopCaptured)
    {
        // Looper Waveform View
        g.setColour(juce::Colour(0xff0d131c));
        g.fillRoundedRectangle(plot, 4.0f);

        g.setColour(kBorderLight.withAlpha(0.45f));
        g.drawHorizontalLine(juce::roundToInt(midY), plot.getX(), plot.getRight());

        const float trimStartX = plot.getX() + snap.loopTrimStart * plot.getWidth();
        const float trimEndX   = plot.getX() + snap.loopTrimEnd   * plot.getWidth();

        // Draw waveform bars
        const float binW = plot.getWidth() / static_cast<float>(NDelay::Processor::kWaveformBins);
        for (int b = 0; b < NDelay::Processor::kWaveformBins; ++b)
        {
            const float x = plot.getX() + (static_cast<float>(b) + 0.5f) * binW;
            const bool inside = (x >= trimStartX && x <= trimEndX);
            const float amp = std::max(0.04f, loopWaveform[static_cast<size_t>(b)]);
            const float h = amp * halfH * 0.92f;
            const juce::Colour col = snap.loopMuted
                                   ? kCoral.withAlpha(inside ? 0.55f : 0.16f)
                                   : (inside ? kCyan.withAlpha(0.88f) : kTextDim.withAlpha(0.28f));
            g.setColour(col);
            g.fillRoundedRectangle(x - binW * 0.36f, midY - h, std::max(2.0f, binW * 0.72f), h * 2.0f, 1.0f);
        }

        // Shaded trimmed-out margins
        g.setColour(juce::Colours::black.withAlpha(0.42f));
        if (trimStartX > plot.getX())
            g.fillRect(plot.getX(), plot.getY(), trimStartX - plot.getX(), plot.getHeight());
        if (trimEndX < plot.getRight())
            g.fillRect(trimEndX, plot.getY(), plot.getRight() - trimEndX, plot.getHeight());

        // Playhead cursor
        const float playX = plot.getX() + snap.loopPlayheadNorm * plot.getWidth();
        g.setColour(kGold.withAlpha(0.95f));
        g.drawLine(playX, plot.getY() + 2.0f, playX, plot.getBottom() - 2.0f, 1.8f);

        // Draggable Trim Handles (Start & End)
        auto drawTrimHandle = [&](float hx, const juce::String& tag)
        {
            g.setColour(kCyan);
            g.drawLine(hx, plot.getY(), hx, plot.getBottom(), 2.0f);
            const auto tab = juce::Rectangle<float>(hx - 9.0f, plot.getY(), 18.0f, 14.0f);
            g.fillRoundedRectangle(tab, 3.0f);
            g.setColour(kBgObsidian);
            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.drawText(tag, tab, juce::Justification::centred);
        };
        drawTrimHandle(trimStartX, "S");
        drawTrimHandle(trimEndX,   "E");

        // Footer hint inside plot
        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(kCyan.withAlpha(0.85f));
        g.drawText("DRAG S / E TO TRIM (ZERO-CROSS)  |  SHIFT+DRAG TO DAW",
                   juce::roundToInt(plot.getX() + 4.0f), juce::roundToInt(plot.getBottom() + 3.0f),
                   360, 12, juce::Justification::left);

        g.setColour(kGold);
        g.drawText("LEN: " + nbundle::fmtMs(snap.loopLengthMs)
                   + (snap.loopReversed ? "  |  REV" : ""),
                   juce::roundToInt(plot.getRight() - 180.0f), juce::roundToInt(plot.getBottom() + 3.0f),
                   176, 12, juce::Justification::right);
        return;
    }

    // Standard Echo Tap Plot
    const float maxTap   = std::max(snap.effectiveTimeLMs, snap.effectiveTimeRMs);
    const float windowMs = (maxTap > 3800.0f) ? 8000.0f
                         : (maxTap > 1800.0f) ? 4000.0f
                         : (maxTap > 900.0f)  ? 2000.0f : 2000.0f;

    constexpr int numGrid = 8;
    for (int i = 0; i <= numGrid; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(numGrid);
        const float gx   = plot.getX() + norm * plot.getWidth();
        g.setColour(juce::Colour(0xff1b212d).withAlpha(i % 2 == 0 ? 0.85f : 0.45f));
        g.drawVerticalLine(juce::roundToInt(gx), plot.getY(), plot.getBottom());

        if (i % 2 == 0)
        {
            const float tMs = norm * windowMs;
            const juce::String lbl = (tMs < 1.0f) ? "0 ms"
                                   : (tMs >= 1000.0f ? juce::String(tMs * 0.001f, 1) + " s"
                                                     : juce::String(static_cast<int>(tMs)) + " ms");
            g.setFont(juce::Font(juce::FontOptions(8.5f)));
            g.setColour(kTextDim);
            g.drawText(lbl, juce::roundToInt(gx) - 18, juce::roundToInt(plot.getBottom() + 3.0f),
                       38, 12, juce::Justification::centred);
        }
    }

    g.setColour(kBorderLight.withAlpha(0.65f));
    g.drawHorizontalLine(juce::roundToInt(midY), plot.getX(), plot.getRight());

    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(snap.muteLActive ? kTextDim : kAmber.withAlpha(0.85f));
    g.drawText(snap.msModeActive ? "M" : (snap.muteLActive ? "L (M)" : "L"),
               juce::roundToInt(plot.getX() + 4.0f), juce::roundToInt(plot.getY() + 2.0f), 34, 12, juce::Justification::left);
    g.setColour(snap.muteRActive ? kTextDim : kSky.withAlpha(0.85f));
    g.drawText(snap.msModeActive ? "S" : (snap.muteRActive ? "R (M)" : "R"),
               juce::roundToInt(plot.getX() + 4.0f), juce::roundToInt(plot.getBottom() - 14.0f), 34, 12, juce::Justification::left);

    // Dry impulse stem at t = 0
    {
        const float x0 = plot.getX() + 1.5f;
        const float dryH = halfH * 0.85f;
        g.setColour(kTextMain.withAlpha(0.45f));
        g.drawLine(x0, midY - dryH, x0, midY + dryH, 2.0f);
    }

    const float tL = std::max(5.0f, snap.effectiveTimeLMs);
    const float tR = std::max(5.0f, snap.effectiveTimeRMs);
    const float fbL = snap.freezeActive ? 0.98f : juce::jlimit(0.0f, 0.96f, snap.feedbackPct * 0.01f);
    const float fbR = snap.freezeActive ? 0.98f : juce::jlimit(0.0f, 0.96f, snap.feedbackRPct * 0.01f);
    const float wetBoostL = (snap.muteLActive ? 0.25f : 1.0f) * (0.72f + 0.28f * std::min(1.0f, smoothWetL * 2.5f));
    const float wetBoostR = (snap.muteRActive ? 0.25f : 1.0f) * (0.72f + 0.28f * std::min(1.0f, smoothWetR * 2.5f));

    juce::Path envL, envR;
    bool envLStarted = false, envRStarted = false;

    auto drawTap = [&](float timeMs, float amp, bool isLeft)
    {
        if (timeMs > windowMs || amp < 0.015f)
            return;

        const float x    = plot.getX() + (timeMs / windowMs) * plot.getWidth();
        const float h    = amp * halfH * (isLeft ? wetBoostL : wetBoostR);
        const float yTip = isLeft ? (midY - h) : (midY + h);
        const juce::Colour col = snap.freezeActive ? kCyan : (isLeft ? kAmber : kSky);

        g.setColour(col.withAlpha(0.18f * amp));
        g.drawLine(x, midY, x, yTip, 6.0f);
        g.setColour(col.withAlpha(0.45f + 0.55f * amp));
        g.drawLine(x, midY, x, yTip, 2.0f);
        g.setColour(col.brighter(0.25f).withAlpha(0.65f + 0.35f * amp));
        g.fillEllipse(x - 2.6f, yTip - 2.6f, 5.2f, 5.2f);

        if (isLeft)
        {
            if (!envLStarted) { envL.startNewSubPath(x, yTip); envLStarted = true; }
            else envL.lineTo(x, yTip);
        }
        else
        {
            if (!envRStarted) { envR.startNewSubPath(x, yTip); envRStarted = true; }
            else envR.lineTo(x, yTip);
        }
    };

    const int tapPatIdx = juce::jlimit(0, NDelay::params::kTapPatternCount - 1, snap.tapPattern);
    if (tapPatIdx != NDelay::params::kTapPatternSingle)
    {
        const auto& spec = NDelay::params::getTapPatternSpec(tapPatIdx);
        float amp = 1.0f;
        for (int n = 0; n < 16 && amp >= 0.02f; ++n)
        {
            const float baseL = static_cast<float>(n) * tL;
            const float baseR = static_cast<float>(n) * tR;
            if (baseL > windowMs && baseR > windowMs) break;
            const float warpExp = std::exp(-snap.tapWarpPct * 0.01f * 1.15f);
            for (int k = 0; k < spec.count; ++k)
            {
                const auto& td = spec.taps[static_cast<size_t>(k)];
                const float wRatio = (std::abs(snap.tapWarpPct) > 0.5f)
                                   ? std::pow(juce::jlimit(0.05f, 1.0f, td.ratio), warpExp)
                                   : td.ratio;
                const float tapAmp = amp * td.gain;
                if (snap.msModeActive)
                {
                    drawTap(baseL + wRatio * tL, tapAmp, true);
                    drawTap(baseR + wRatio * tR, tapAmp, false);
                }
                else
                {
                    const float panAngle = (td.pan + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
                    const float tapT = baseL + wRatio * tL;
                    drawTap(tapT, tapAmp * std::cos(panAngle), true);
                    drawTap(tapT, tapAmp * std::sin(panAngle), false);
                }
            }
            amp *= (fbL > 0.001f ? fbL : 0.0f);
        }
    }
    else if (snap.pingPongActive || algoIdx == NDelay::params::kAlgoPingPong || algoIdx == NDelay::params::kAlgoCrissX)
    {
        float t = tL;
        float amp = 1.0f;
        bool leftTurn = true;
        for (int n = 0; n < 32 && t <= windowMs && amp >= 0.015f; ++n)
        {
            drawTap(t, amp, leftTurn);
            amp *= leftTurn ? fbL : fbR;
            leftTurn = !leftTurn;
            t += leftTurn ? tL : tR;
        }
    }
    else if (algoIdx == NDelay::params::kAlgoSeries)
    {
        float ampL = 1.0f;
        for (int n = 1; n <= 16; ++n)
        {
            const float t = tL * static_cast<float>(n);
            if (t > windowMs || ampL < 0.015f) break;
            drawTap(t, ampL, true);
            drawTap(t + tR, ampL * 0.85f, false);
            ampL *= fbL;
        }
    }
    else
    {
        float ampL = 1.0f;
        for (int n = 1; n <= 32; ++n)
        {
            const float t = tL * static_cast<float>(n);
            if (t > windowMs || ampL < 0.015f) break;
            drawTap(t, ampL, true);
            ampL *= fbL;
        }
        float ampR = 1.0f;
        for (int n = 1; n <= 32; ++n)
        {
            const float t = tR * static_cast<float>(n);
            if (t > windowMs || ampR < 0.015f) break;
            drawTap(t, ampR, false);
            ampR *= fbR;
        }
    }

    if (envLStarted)
    {
        g.setColour((snap.freezeActive ? kCyan : kAmber).withAlpha(0.38f));
        g.strokePath(envL, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    if (envRStarted)
    {
        g.setColour((snap.freezeActive ? kCyan : kSky).withAlpha(0.38f));
        g.strokePath(envR, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Dynamic Runaway / Self-Oscillation warning badge
    if (snap.runawayRisk && !snap.freezeActive)
    {
        const auto warnArea = juce::Rectangle<float>(plot.getRight() - 114.0f, plot.getY() + 4.0f, 108.0f, 16.0f);
        g.setColour(kCoral.withAlpha(0.24f));
        g.fillRoundedRectangle(warnArea, 3.5f);
        g.setColour(kCoral);
        g.drawRoundedRectangle(warnArea, 3.5f, 0.9f);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.drawText("SELF-OSC ZONE", warnArea, juce::Justification::centred);
    }
}

// ============================================================================
// Main Plugin Editor (1080 x 672)
// ============================================================================
NDelayAudioProcessorEditor::NDelayAudioProcessorEditor(NDelayAudioProcessor& p)
    : AudioProcessorEditor(&p)
    , processor(p)
{
    setLookAndFeel(&lookAndFeel);

    auto& state = processor.getState();

    // Header buttons
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("solidOn", true);
    powerBtn.getProperties().set("accent", "eab354");
    addAndMakeVisible(powerBtn);
    powerAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::power, powerBtn);

    addAndMakeVisible(prevPresetBtn);
    addAndMakeVisible(presetDisplay);
    addAndMakeVisible(nextPresetBtn);
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("solidOn", true);
    slotBBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    freezeBtn.getProperties().set("accent", "42b8d4");
    freezeBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(freezeBtn);
    freezeAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::freeze, freezeBtn);

    addAndMakeVisible(scaleBtn);

    prevPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    nextPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(1); };
    presetDisplay.onClick = [this]
    {
        if (!presetBrowser) return;
        if (presetBrowser->isOpen()) presetBrowser->close();
        else presetBrowser->open();
    };
    savePresetBtn.onClick = [this] { savePresetDialog(); };

    slotABtn.onClick  = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick  = [this] { processor.selectSlot(true);  refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    undoBtn.onClick   = [this] { processor.getUndoManager().undo(); };
    redoBtn.onClick   = [this] { processor.getUndoManager().redo(); };
    scaleBtn.onClick  = [this] { applyUiScale((scaleIndex + 1) % 4, true); };

    // Upper OLED & shared MeterBridge
    oledDisplay = std::make_unique<DelayOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Performance Strip: LOOPER & SAMPLER
    loopMuteBtn.getProperties().set("accent", "e87b4a");
    loopRevBtn.getProperties().set("accent", "c78cff");
    loopSnapBtn.getProperties().set("accent", "eab354");
    trigPadBtn.getProperties().set("accent", "42b8d4");
    trigPadBtn.getProperties().set("solidOn", true);
    trigSoloBtn.getProperties().set("accent", "f0a038");
    trigFxBtn.getProperties().set("accent", "42c288");
    loopCutRelBtn.getProperties().set("accent", "e87b4a");
    gridLockBtn.getProperties().set("accent", "4ea8e8");
    gridDivBtn.getProperties().set("accent", "4ea8e8");
    loadLoopBtn.getProperties().set("accent", "42b8d4");
    saveLoopBtn.getProperties().set("accent", "eab354");
    throwModeBtn.getProperties().set("accent", "eab354");
    throwHoldBtn.getProperties().set("accent", "f0a038");
    throwHoldBtn.getProperties().set("solidOn", true);
    tapeBrakeBtn.getProperties().set("accent", "e87b4a");
    tapeBrakeBtn.getProperties().set("solidOn", true);

    for (auto* b : std::initializer_list<juce::Button*>{
             &loopMuteBtn, &loopRevBtn, &loopSnapBtn, &trigPadBtn, &trigSoloBtn, &trigFxBtn,
             &loopCutRelBtn, &gridLockBtn, &gridDivBtn, &loadLoopBtn, &saveLoopBtn,
             &throwModeBtn, &throwHoldBtn, &tapeBrakeBtn })
        addAndMakeVisible(*b);

    loopMuteAtt   = std::make_unique<ButtonAttachment>(state, NDelay::params::loopMute,   loopMuteBtn);
    loopRevAtt    = std::make_unique<ButtonAttachment>(state, NDelay::params::loopRev,    loopRevBtn);
    loopSnapAtt   = std::make_unique<ButtonAttachment>(state, NDelay::params::loopSnap,   loopSnapBtn);
    loopCutRelAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::loopCutRel, loopCutRelBtn);
    trigSoloAtt   = std::make_unique<ButtonAttachment>(state, NDelay::params::trigSolo,   trigSoloBtn);
    trigFxAtt     = std::make_unique<ButtonAttachment>(state, NDelay::params::trigFx,     trigFxBtn);
    gridLockAtt   = std::make_unique<ButtonAttachment>(state, NDelay::params::gridLock,   gridLockBtn);
    throwModeAtt  = std::make_unique<ButtonAttachment>(state, NDelay::params::throwMode,  throwModeBtn);
    tapeBrakeAtt  = std::make_unique<ButtonAttachment>(state, NDelay::params::tapeBrake,  tapeBrakeBtn);

    throwHoldBtn.onStateChange = [this]
    {
        const bool down = throwHoldBtn.isDown();
        nbundle::dsp::setParamPlain(processor.getState(), NDelay::params::throwHold, down ? 1.0f : 0.0f);
    };

    trigPadBtn.onClick = [this] { processor.triggerPad(); };
    gridDivBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::gridDiv, NDelay::params::kGridSixteenth);
        nbundle::dsp::setParamPlain(st, NDelay::params::gridDiv, static_cast<float>((cur + 1) % NDelay::params::kGridCount));
        refreshControlStates();
    };
    loadLoopBtn.onClick = [this] { loadLoopWavDialog(); };
    saveLoopBtn.onClick = [this] { saveLoopWavDialog(); };

    configureLinearMiniSlider(loopPitchSlider,     "42b8d4", 0.0);
    configureLinearMiniSlider(loopTuneSlider,      "eab354", 0.0);
    configureLinearMiniSlider(trigGainSlider,      "42c288", 0.0);
    configureLinearMiniSlider(loopTrimStartSlider, "42b8d4", 0.0);
    configureLinearMiniSlider(loopTrimEndSlider,   "42b8d4", 1.0);
    configureLinearMiniSlider(tapWarpSlider,       "eab354", 0.0);
    configureLinearMiniSlider(filterQSlider,       "e87b4a", 0.71);
    configureLinearMiniSlider(envToLpfSlider,      "c78cff", 0.0);

    for (auto* s : { &loopPitchSlider, &loopTuneSlider, &trigGainSlider, &loopTrimStartSlider, &loopTrimEndSlider,
                     &tapWarpSlider, &filterQSlider, &envToLpfSlider })
    {
        addAndMakeVisible(*s);
        s->onValueChange = [this] { repaint(); };
    }
    loopPitchAtt     = std::make_unique<SliderAttachment>(state, NDelay::params::loopPitch,     loopPitchSlider);
    loopTuneAtt      = std::make_unique<SliderAttachment>(state, NDelay::params::loopTune,      loopTuneSlider);
    trigGainAtt      = std::make_unique<SliderAttachment>(state, NDelay::params::trigGain,      trigGainSlider);
    loopTrimStartAtt = std::make_unique<SliderAttachment>(state, NDelay::params::loopTrimStart, loopTrimStartSlider);
    loopTrimEndAtt   = std::make_unique<SliderAttachment>(state, NDelay::params::loopTrimEnd,   loopTrimEndSlider);
    tapWarpAtt       = std::make_unique<SliderAttachment>(state, NDelay::params::tapWarp,       tapWarpSlider);
    filterQAtt       = std::make_unique<SliderAttachment>(state, NDelay::params::filterQ,       filterQSlider);
    envToLpfAtt      = std::make_unique<SliderAttachment>(state, NDelay::params::envToLpf,      envToLpfSlider);

    // Card 1: MODE & TIME
    for (int i = 0; i < NDelay::params::kModeCount; ++i)
    {
        auto& b = modeBtns[static_cast<size_t>(i)];
        b.setButtonText(NDelay::params::kModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NDelay::params::mode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    syncBtn.getProperties().set("accent", "4ea8e8");
    linkBtn.getProperties().set("accent", "eab354");
    pingPongBtn.getProperties().set("accent", "42b8d4");
    tapBtn.getProperties().set("accent", "f0a038");
    multiplyBtn.getProperties().set("accent", "f0a038");
    timeModeBtn.getProperties().set("accent", "42b8d4");
    tapPatternBtn.getProperties().set("accent", "eab354");
    primeStepsBtn.getProperties().set("accent", "42c288");
    liveRevBtn.getProperties().set("accent", "c78cff");
    sendShapeBtn.getProperties().set("accent", "42b8d4");

    for (auto* b : std::initializer_list<juce::Button*>{
             &syncBtn, &linkBtn, &pingPongBtn, &tapBtn, &multiplyBtn, &timeModeBtn, &tapPatternBtn, &primeStepsBtn,
             &liveRevBtn, &sendShapeBtn })
        addAndMakeVisible(*b);

    syncAtt       = std::make_unique<ButtonAttachment>(state, NDelay::params::sync, syncBtn);
    linkAtt       = std::make_unique<ButtonAttachment>(state, NDelay::params::link, linkBtn);
    pingPongAtt   = std::make_unique<ButtonAttachment>(state, NDelay::params::pingPong, pingPongBtn);
    primeStepsAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::primeSteps, primeStepsBtn);
    liveRevAtt    = std::make_unique<ButtonAttachment>(state, NDelay::params::liveRev, liveRevBtn);

    sendShapeBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::sendShape, NDelay::params::kSendFull);
        nbundle::dsp::setParamPlain(st, NDelay::params::sendShape, static_cast<float>((cur + 1) % NDelay::params::kSendCount));
        refreshControlStates();
    };

    tapBtn.onClick = [this] { handleTapTempo(); };
    multiplyBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::multiply, NDelay::params::kMult1X);
        nbundle::dsp::setParamPlain(st, NDelay::params::multiply, static_cast<float>((cur + 1) % NDelay::params::kMultCount));
        refreshControlStates();
    };
    timeModeBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::timeMode, NDelay::params::kTimeModeRepitch);
        const int next = (cur == NDelay::params::kTimeModeRepitch) ? NDelay::params::kTimeModeFade : NDelay::params::kTimeModeRepitch;
        nbundle::dsp::setParamPlain(st, NDelay::params::timeMode, static_cast<float>(next));
        refreshControlStates();
    };
    tapPatternBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::tapPattern, NDelay::params::kTapPatternSingle);
        nbundle::dsp::setParamPlain(st, NDelay::params::tapPattern, static_cast<float>((cur + 1) % NDelay::params::kTapPatternCount));
        refreshControlStates();
    };

    // Card 2: FEEDBACK & TONE buttons
    routingAlgoBtn.getProperties().set("accent", "e87b4a");
    pitchFbBtn.getProperties().set("accent", "c78cff");
    fbLinkBtn.getProperties().set("accent", "eab354");
    cleanFirstBtn.getProperties().set("accent", "42b8d4");
    phaseInvBtn.getProperties().set("accent", "f0a038");

    for (auto* b : std::initializer_list<juce::Button*>{
             &routingAlgoBtn, &pitchFbBtn, &fbLinkBtn, &cleanFirstBtn, &phaseInvBtn })
        addAndMakeVisible(*b);

    fbLinkAtt     = std::make_unique<ButtonAttachment>(state, NDelay::params::fbLink, fbLinkBtn);
    cleanFirstAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::cleanFirstTap, cleanFirstBtn);

    routingAlgoBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::routingAlgo, NDelay::params::kAlgoParallel);
        nbundle::dsp::setParamPlain(st, NDelay::params::routingAlgo, static_cast<float>((cur + 1) % NDelay::params::kAlgoCount));
        refreshControlStates();
    };
    pitchFbBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::pitchFb, NDelay::params::kPitchFbOff);
        nbundle::dsp::setParamPlain(st, NDelay::params::pitchFb, static_cast<float>((cur + 1) % NDelay::params::kPitchFbCount));
        refreshControlStates();
    };
    phaseInvBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::phaseInv, NDelay::params::kPhaseNorm);
        nbundle::dsp::setParamPlain(st, NDelay::params::phaseInv, static_cast<float>((cur + 1) % NDelay::params::kPhaseCount));
        refreshControlStates();
    };

    // Card 3: MOD & DUCKING buttons
    extScBtn.getProperties().set("accent", "f0a038");
    extScModeBtn.getProperties().set("accent", "42b8d4");
    modShapeBtn.getProperties().set("accent", "c78cff");
    modSyncBtn.getProperties().set("accent", "4ea8e8");

    for (auto* b : std::initializer_list<juce::Button*>{ &extScBtn, &extScModeBtn, &modShapeBtn, &modSyncBtn })
        addAndMakeVisible(*b);

    extScAtt   = std::make_unique<ButtonAttachment>(state, NDelay::params::extSc, extScBtn);
    modSyncAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::modSync, modSyncBtn);

    extScModeBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::extScMode, NDelay::params::kExtScDuck);
        nbundle::dsp::setParamPlain(st, NDelay::params::extScMode, static_cast<float>((cur + 1) % NDelay::params::kExtScCount));
        refreshControlStates();
    };
    modShapeBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::modShape, NDelay::params::kModSine);
        nbundle::dsp::setParamPlain(st, NDelay::params::modShape, static_cast<float>((cur + 1) % NDelay::params::kModCount));
        refreshControlStates();
    };

    // Card 4: OUTPUT & MIX buttons
    msModeBtn.getProperties().set("accent", "42b8d4");
    bypassKeepBtn.getProperties().set("accent", "eab354");
    muteLBtn.getProperties().set("accent", "e87b4a");
    muteRBtn.getProperties().set("accent", "e87b4a");
    killDryBtn.getProperties().set("accent", "e87b4a");
    mixLockBtn.getProperties().set("accent", "42c288");

    for (auto* b : std::initializer_list<juce::Button*>{
             &msModeBtn, &bypassKeepBtn, &muteLBtn, &muteRBtn, &killDryBtn, &mixLockBtn })
        addAndMakeVisible(*b);

    msModeAtt     = std::make_unique<ButtonAttachment>(state, NDelay::params::msMode,     msModeBtn);
    bypassKeepAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::bypassKeep, bypassKeepBtn);
    muteLAtt      = std::make_unique<ButtonAttachment>(state, NDelay::params::muteL,      muteLBtn);
    muteRAtt      = std::make_unique<ButtonAttachment>(state, NDelay::params::muteR,      muteRBtn);
    killDryAtt    = std::make_unique<ButtonAttachment>(state, NDelay::params::killDry,    killDryBtn);
    mixLockAtt    = std::make_unique<ButtonAttachment>(state, NDelay::params::mixLock,    mixLockBtn);

    // Configure rotaries via shared NBundleLookAndFeel helpers
    nbundle::configureRotary(timeLSlider,       "f0a038", false, 375.0);
    nbundle::configureRotary(timeRSlider,       "4ea8e8", false, 375.0);
    nbundle::configureRotary(divLSlider,        "f0a038", false, 8.0);
    nbundle::configureRotary(divRSlider,        "4ea8e8", false, 6.0);
    nbundle::configureRotary(offsetSlider,      "eab354", true,  0.0);
    nbundle::configureRotary(delayAdjustSlider, "42c288", true,  1.0);

    nbundle::configureRotary(feedbackSlider,  "eab354", false, 42.0);
    nbundle::configureRotary(fbRSlider,       "4ea8e8", false, 42.0);
    nbundle::configureRotary(crossFbSlider,   "4ea8e8", false, 0.0);
    nbundle::configureRotary(driveSlider,     "e87b4a", false, 18.0);
    nbundle::configureRotary(hpfSlider,       "e87b4a", false, 120.0);
    nbundle::configureRotary(lpfSlider,       "4ea8e8", false, 8500.0);
    nbundle::configureRotary(diffusionSlider, "42b8d4", false, 0.0);

    nbundle::configureRotary(modRateSlider,  "c78cff", false, 0.65);
    nbundle::configureRotary(modDivSlider,   "c78cff", false, 8.0);
    nbundle::configureRotary(modDepthSlider, "c78cff", false, 16.0);
    nbundle::configureRotary(duckSlider,     "f0a038", false, 22.0);
    nbundle::configureRotary(duckThrSlider,  "f0a038", false, -24.0);
    nbundle::configureRotary(duckRelSlider,  "f0a038", false, 180.0);

    nbundle::configureRotary(panLSlider,     "f0a038", true,  -100.0);
    nbundle::configureRotary(panRSlider,     "4ea8e8", true,   100.0);
    nbundle::configureRotary(widthSlider,    "4ea8e8", false,  100.0);
    nbundle::configureRotary(outputSlider,   "eab354", true,   0.0);
    nbundle::configureRotary(mixSlider,      "42c288", false,  32.0);

    for (auto* s : { &timeLSlider, &timeRSlider, &divLSlider, &divRSlider, &offsetSlider, &delayAdjustSlider,
                     &feedbackSlider, &fbRSlider, &crossFbSlider, &driveSlider, &hpfSlider, &lpfSlider, &diffusionSlider,
                     &modRateSlider, &modDivSlider, &modDepthSlider, &duckSlider, &duckThrSlider, &duckRelSlider,
                     &panLSlider, &panRSlider, &widthSlider, &outputSlider, &mixSlider })
    {
        addAndMakeVisible(*s);
        s->onValueChange = [this] { repaint(); };
    }

    timeLAtt       = std::make_unique<SliderAttachment>(state, NDelay::params::timeL,       timeLSlider);
    timeRAtt       = std::make_unique<SliderAttachment>(state, NDelay::params::timeR,       timeRSlider);
    divLAtt        = std::make_unique<SliderAttachment>(state, NDelay::params::divL,        divLSlider);
    divRAtt        = std::make_unique<SliderAttachment>(state, NDelay::params::divR,        divRSlider);
    offsetAtt      = std::make_unique<SliderAttachment>(state, NDelay::params::offset,      offsetSlider);
    delayAdjustAtt = std::make_unique<SliderAttachment>(state, NDelay::params::delayAdjust, delayAdjustSlider);

    feedbackAtt  = std::make_unique<SliderAttachment>(state, NDelay::params::feedback,  feedbackSlider);
    fbRAtt       = std::make_unique<SliderAttachment>(state, NDelay::params::fbR,       fbRSlider);
    crossFbAtt   = std::make_unique<SliderAttachment>(state, NDelay::params::crossFb,   crossFbSlider);
    driveAtt     = std::make_unique<SliderAttachment>(state, NDelay::params::drive,     driveSlider);
    hpfAtt       = std::make_unique<SliderAttachment>(state, NDelay::params::hpf,       hpfSlider);
    lpfAtt       = std::make_unique<SliderAttachment>(state, NDelay::params::lpf,       lpfSlider);
    diffusionAtt = std::make_unique<SliderAttachment>(state, NDelay::params::diffusion, diffusionSlider);

    modRateAtt  = std::make_unique<SliderAttachment>(state, NDelay::params::modRate,  modRateSlider);
    modDivAtt   = std::make_unique<SliderAttachment>(state, NDelay::params::modDiv,   modDivSlider);
    modDepthAtt = std::make_unique<SliderAttachment>(state, NDelay::params::modDepth, modDepthSlider);
    duckAtt     = std::make_unique<SliderAttachment>(state, NDelay::params::duck,     duckSlider);
    duckThrAtt  = std::make_unique<SliderAttachment>(state, NDelay::params::duckThr,  duckThrSlider);
    duckRelAtt  = std::make_unique<SliderAttachment>(state, NDelay::params::duckRel,  duckRelSlider);

    panLAtt     = std::make_unique<SliderAttachment>(state, NDelay::params::panL,     panLSlider);
    panRAtt     = std::make_unique<SliderAttachment>(state, NDelay::params::panR,     panRSlider);
    widthAtt    = std::make_unique<SliderAttachment>(state, NDelay::params::width,    widthSlider);
    outputAtt   = std::make_unique<SliderAttachment>(state, NDelay::params::output,   outputSlider);
    mixAtt      = std::make_unique<SliderAttachment>(state, NDelay::params::mix,      mixSlider);

    // Overlay Preset Browser added last
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName = "nDelay";
        adapter.filePatterns = "*.ndelaypreset;*.xml";
        adapter.getUserDirectory = [] { return getUserPresetDir(); };
        adapter.listPresets = []() -> std::vector<nbundle::PresetEntry>
        {
            std::vector<nbundle::PresetEntry> entries;
            entries.reserve(NDelay::presets::kFactoryPresets.size() + 16);
            for (int i = 0; i < static_cast<int>(NDelay::presets::kFactoryPresets.size()); ++i)
            {
                const auto& fp = NDelay::presets::kFactoryPresets[static_cast<size_t>(i)];
                nbundle::PresetEntry e;
                e.key = "factory:" + juce::String(i);
                e.name = fp.name;
                e.category = fp.category;
                e.isUser = false;
                e.factoryIndex = i;
                entries.push_back(std::move(e));
            }
            auto userDir = getUserPresetDir();
            if (userDir.isDirectory())
            {
                auto files = userDir.findChildFiles(juce::File::findFiles, true, "*.ndelaypreset;*.xml");
                files.sort();
                for (const auto& f : files)
                {
                    nbundle::PresetEntry e;
                    e.key = "user:" + f.getFullPathName();
                    e.name = f.getFileNameWithoutExtension();
                    e.category = "User";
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
        adapter.loadPreset = [this](const nbundle::PresetEntry& entry, juce::String& statusOut) -> bool
        {
            if (entry.isUser)
            {
                if (processor.loadPresetFromFile(entry.file))
                {
                    currentUserPresetPath = entry.file.getFullPathName();
                    statusOut = "Loaded user preset: " + entry.name;
                    return true;
                }
                statusOut = "Failed to load preset file.";
                return false;
            }
            currentUserPresetPath.clear();
            processor.setCurrentProgram(entry.factoryIndex);
            statusOut = "Loaded: " + entry.name + " (" + nbundle::cleanCategoryName(entry.category) + ")";
            return true;
        };
        adapter.onSaveAs = [this] { savePresetDialog(); };
        adapter.onInit = [this]
        {
            currentUserPresetPath.clear();
            int initIdx = 15;
            for (int i = 0; i < static_cast<int>(NDelay::presets::kFactoryPresets.size()); ++i)
            {
                if (juce::String(NDelay::presets::kFactoryPresets[static_cast<size_t>(i)].name) == "Init Clean Studio Delay")
                {
                    initIdx = i;
                    break;
                }
            }
            processor.setCurrentProgram(initIdx);
        };
        adapter.importPreset = [this](const juce::File& src, juce::String& statusOut) -> bool
        {
            auto dir = getUserPresetDir();
            dir.createDirectory();
            auto dest = dir.getChildFile(src.getFileName());
            if (src != dest)
                src.copyFileTo(dest);
            if (processor.loadPresetFromFile(dest))
            {
                currentUserPresetPath = dest.getFullPathName();
                statusOut = "Imported: " + dest.getFileNameWithoutExtension();
                return true;
            }
            statusOut = "Invalid nDelay preset file.";
            return false;
        };
        adapter.onPresetChanged = [this] { refreshControlStates(); };

        presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
        addChildComponent(*presetBrowser);
    }

    const float savedScale = nbundle::loadSavedUiScale("nDelay", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseWidth, kBaseHeight);
    applyUiScale(scaleIndex, false);
    refreshControlStates();
    startTimerHz(30);
}

NDelayAudioProcessorEditor::~NDelayAudioProcessorEditor()
{
    restoreAudition();
    stopTimer();
    setLookAndFeel(nullptr);
}

void NDelayAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(sc);
    setSize(kBaseWidth, kBaseHeight);
    if (persist)
        nbundle::saveUiScale("nDelay", sc);
}

juce::File NDelayAudioProcessorEditor::getUserPresetDir()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("nBundle Audio")
        .getChildFile("nDelay")
        .getChildFile("Presets");
}

juce::File NDelayAudioProcessorEditor::getUserLoopDir()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("nBundle Audio")
        .getChildFile("nDelay")
        .getChildFile("Loops");
}

void NDelayAudioProcessorEditor::savePresetDialog()
{
    auto dir = getUserPresetDir();
    dir.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser>("Save nDelay Preset", dir, "*.ndelaypreset");
    juce::Component::SafePointer<NDelayAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f != juce::File())
                                 {
                                     if (!f.hasFileExtension(".ndelaypreset"))
                                         f = f.withFileExtension(".ndelaypreset");
                                     if (safeThis->processor.savePresetToFile(f))
                                     {
                                         safeThis->currentUserPresetPath = f.getFullPathName();
                                         if (safeThis->presetBrowser)
                                             safeThis->presetBrowser->refresh();
                                         safeThis->updatePresetDisplay();
                                     }
                                 }
                             });
}

void NDelayAudioProcessorEditor::saveLoopWavDialog()
{
    auto dir = getUserLoopDir();
    dir.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser>("Save Captured Loop WAV", dir.getChildFile("nDelay_Loop.wav"), "*.wav");
    juce::Component::SafePointer<NDelayAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f != juce::File())
                                 {
                                     if (!f.hasFileExtension(".wav"))
                                         f = f.withFileExtension(".wav");
                                     const bool trimmed = juce::ModifierKeys::currentModifiers.isShiftDown();
                                     if (safeThis->processor.saveLoopToWav(f, trimmed))
                                         safeThis->helpStripText = "Saved loop WAV: " + f.getFileName();
                                     else
                                         safeThis->helpStripText = "No captured loop audio to save. Engage FREEZE first.";
                                     safeThis->repaint(safeThis->helpStripRect);
                                 }
                             });
}

void NDelayAudioProcessorEditor::loadLoopWavDialog()
{
    auto dir = getUserLoopDir();
    dir.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser>("Load Loop WAV into TRIG Pad", dir, "*.wav;*.aif;*.aiff");
    juce::Component::SafePointer<NDelayAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f.existsAsFile())
                                 {
                                     if (safeThis->processor.loadLoopFromWav(f))
                                         safeThis->helpStripText = "Loaded loop WAV into TRIG Pad: " + f.getFileName();
                                     else
                                         safeThis->helpStripText = "Failed to load WAV file.";
                                     safeThis->repaint(safeThis->helpStripRect);
                                 }
                             });
}

void NDelayAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    juce::String cat;
    if (!isUser)
    {
        const int idx = processor.getCurrentProgram();
        if (idx >= 0 && idx < static_cast<int>(NDelay::presets::kFactoryPresets.size()))
            cat = nbundle::cleanCategoryName(NDelay::presets::kFactoryPresets[static_cast<size_t>(idx)].category);
    }
    presetDisplay.setContent(isUser ? "USER" : "FACTORY", processor.getCurrentPresetName(), cat, nbundle::theme::kGold);
}

void NDelayAudioProcessorEditor::refreshControlStates()
{
    auto& state = processor.getState();

    updatePresetDisplay();
    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);

    const int modeIdx = juce::jlimit(0, NDelay::params::kModeCount - 1,
                                     nbundle::dsp::loadInt(state, NDelay::params::mode, NDelay::params::kModeTape));
    for (int i = 0; i < NDelay::params::kModeCount; ++i)
        modeBtns[static_cast<size_t>(i)].setToggleState(i == modeIdx, juce::dontSendNotification);

    const bool syncOn     = nbundle::dsp::loadBool(state, NDelay::params::sync, false);
    const bool linkOn     = nbundle::dsp::loadBool(state, NDelay::params::link, true);
    const bool fbLinkOn   = nbundle::dsp::loadBool(state, NDelay::params::fbLink, true);
    const bool modSyncOn  = nbundle::dsp::loadBool(state, NDelay::params::modSync, false);
    const bool killDryOn  = nbundle::dsp::loadBool(state, NDelay::params::killDry, false);
    const int  timeModeIdx = juce::jlimit(0, NDelay::params::kTimeModeCount - 1,
                                          nbundle::dsp::loadInt(state, NDelay::params::timeMode, NDelay::params::kTimeModeRepitch));

    timeLSlider.setVisible(!syncOn);
    timeRSlider.setVisible(!syncOn);
    divLSlider.setVisible(syncOn);
    divRSlider.setVisible(syncOn);
    timeRSlider.setEnabled(!linkOn);
    divRSlider.setEnabled(!linkOn);
    tapBtn.setEnabled(!syncOn);
    mixSlider.setEnabled(!killDryOn);

    // FB Link switches top-middle knob between CROSS FB (linked) and FB R (independent)
    crossFbSlider.setVisible(fbLinkOn);
    fbRSlider.setVisible(!fbLinkOn);

    // VCO Sync switches mod rate knob between Hz and synced division
    modRateSlider.setVisible(!modSyncOn);
    modDivSlider.setVisible(modSyncOn);

    const int multIdx = juce::jlimit(0, NDelay::params::kMultCount - 1,
                                     nbundle::dsp::loadInt(state, NDelay::params::multiply, NDelay::params::kMult1X));
    multiplyBtn.setButtonText(NDelay::params::kMultiplyNames[static_cast<size_t>(multIdx)]);
    multiplyBtn.setToggleState(multIdx > 0, juce::dontSendNotification);

    const int algoIdx = juce::jlimit(0, NDelay::params::kAlgoCount - 1,
                                     nbundle::dsp::loadInt(state, NDelay::params::routingAlgo, NDelay::params::kAlgoParallel));
    routingAlgoBtn.setButtonText(NDelay::params::kRoutingAlgoNames[static_cast<size_t>(algoIdx)]);
    routingAlgoBtn.setToggleState(algoIdx != NDelay::params::kAlgoParallel, juce::dontSendNotification);

    const bool legacyPP = (modeIdx == NDelay::params::kModePingPong || algoIdx == NDelay::params::kAlgoPingPong);
    pingPongBtn.setEnabled(!legacyPP);
    pingPongBtn.setToggleState(legacyPP ? true : nbundle::dsp::loadBool(state, NDelay::params::pingPong, false),
                               juce::dontSendNotification);

    const bool isFade = (timeModeIdx == NDelay::params::kTimeModeFade);
    timeModeBtn.setButtonText(NDelay::params::kTimeModeNames[static_cast<size_t>(timeModeIdx)]);
    timeModeBtn.setToggleState(isFade, juce::dontSendNotification);

    const int tapPatIdx = juce::jlimit(0, NDelay::params::kTapPatternCount - 1,
                                       nbundle::dsp::loadInt(state, NDelay::params::tapPattern, NDelay::params::kTapPatternSingle));
    tapPatternBtn.setButtonText(NDelay::params::kTapPatternNames[static_cast<size_t>(tapPatIdx)]);
    tapPatternBtn.setToggleState(tapPatIdx != NDelay::params::kTapPatternSingle, juce::dontSendNotification);

    const int pitchIdx = juce::jlimit(0, NDelay::params::kPitchFbCount - 1,
                                      nbundle::dsp::loadInt(state, NDelay::params::pitchFb, NDelay::params::kPitchFbOff));
    pitchFbBtn.setButtonText(pitchIdx == NDelay::params::kPitchFbOff
                                 ? "PITCH: OFF"
                                 : (pitchIdx >= NDelay::params::kPitchFbDetune
                                        ? juce::String(NDelay::params::kPitchFbNames[static_cast<size_t>(pitchIdx)])
                                        : juce::String("PITCH ") + NDelay::params::kPitchFbNames[static_cast<size_t>(pitchIdx)]));
    pitchFbBtn.setToggleState(pitchIdx != NDelay::params::kPitchFbOff, juce::dontSendNotification);

    const int sendIdx = juce::jlimit(0, NDelay::params::kSendCount - 1,
                                     nbundle::dsp::loadInt(state, NDelay::params::sendShape, NDelay::params::kSendFull));
    sendShapeBtn.setButtonText(NDelay::params::kSendShapeNames[static_cast<size_t>(sendIdx)]);
    sendShapeBtn.setToggleState(sendIdx != NDelay::params::kSendFull, juce::dontSendNotification);

    const bool throwModeOn = nbundle::dsp::loadBool(state, NDelay::params::throwMode, false);
    throwHoldBtn.setEnabled(throwModeOn);
    throwHoldBtn.setToggleState(throwModeOn && throwHoldBtn.isDown(), juce::dontSendNotification);

    const int phaseIdx = juce::jlimit(0, NDelay::params::kPhaseCount - 1,
                                      nbundle::dsp::loadInt(state, NDelay::params::phaseInv, NDelay::params::kPhaseNorm));
    phaseInvBtn.setButtonText(NDelay::params::kPhaseInvNames[static_cast<size_t>(phaseIdx)]);
    phaseInvBtn.setToggleState(phaseIdx != NDelay::params::kPhaseNorm, juce::dontSendNotification);

    const int scModeIdx = juce::jlimit(0, NDelay::params::kExtScCount - 1,
                                       nbundle::dsp::loadInt(state, NDelay::params::extScMode, NDelay::params::kExtScDuck));
    extScModeBtn.setButtonText(NDelay::params::kExtScModeNames[static_cast<size_t>(scModeIdx)]);
    extScModeBtn.setToggleState(scModeIdx == NDelay::params::kExtScAuxIn, juce::dontSendNotification);

    const int modShapeIdx = juce::jlimit(0, NDelay::params::kModCount - 1,
                                         nbundle::dsp::loadInt(state, NDelay::params::modShape, NDelay::params::kModSine));
    modShapeBtn.setButtonText(juce::String("SHAPE: ") + NDelay::params::kModShapeNames[static_cast<size_t>(modShapeIdx)]);
    modShapeBtn.setToggleState(modShapeIdx != NDelay::params::kModSine, juce::dontSendNotification);

    const bool msOn = nbundle::dsp::loadBool(state, NDelay::params::msMode, false);
    msModeBtn.setButtonText(msOn ? "M/S" : "L/R");

    const bool soloOn = nbundle::dsp::loadBool(state, NDelay::params::trigSolo, false);
    trigSoloBtn.setButtonText(soloOn ? "SOLO" : "LAYER");

    const int gridDivIdx = juce::jlimit(0, NDelay::params::kGridCount - 1,
                                        nbundle::dsp::loadInt(state, NDelay::params::gridDiv, NDelay::params::kGridSixteenth));
    gridDivBtn.setButtonText(NDelay::params::kGridDivNames[static_cast<size_t>(gridDivIdx)]);

    trigPadBtn.setToggleState(currentMeters.trigPlaying || currentMeters.trigArmed, juce::dontSendNotification);
    trigPadBtn.setButtonText(currentMeters.trigArmed   ? "ARMED"
                           : currentMeters.trigPlaying ? "PLAYING"
                           : currentMeters.loopCaptured ? "TRIG PAD"
                                                        : "TRIG (EMPTY)");
}

void NDelayAudioProcessorEditor::handleTapTempo()
{
    auto& state = processor.getState();
    if (nbundle::dsp::loadBool(state, NDelay::params::sync, false))
        return;

    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    if (tapCount > 0)
    {
        const double deltaMs = nowMs - tapHistoryMs[static_cast<size_t>(tapCount - 1)];
        if (deltaMs > 2500.0 || deltaMs < 15.0)
            tapCount = 0;
    }

    if (tapCount < static_cast<int>(tapHistoryMs.size()))
    {
        tapHistoryMs[static_cast<size_t>(tapCount++)] = nowMs;
    }
    else
    {
        for (size_t i = 1; i < tapHistoryMs.size(); ++i)
            tapHistoryMs[i - 1] = tapHistoryMs[i];
        tapHistoryMs.back() = nowMs;
    }

    if (tapCount >= 2)
    {
        const double totalMs = tapHistoryMs[static_cast<size_t>(tapCount - 1)] - tapHistoryMs[0];
        const double avgMs   = juce::jlimit(1.0, 2000.0, totalMs / static_cast<double>(tapCount - 1));
        nbundle::dsp::setParamPlain(state, NDelay::params::timeL, static_cast<float>(avgMs));
        if (nbundle::dsp::loadBool(state, NDelay::params::link, true))
            nbundle::dsp::setParamPlain(state, NDelay::params::timeR, static_cast<float>(avgMs));
        repaint();
    }
}

void NDelayAudioProcessorEditor::restoreAudition()
{
    if (auditionActive && auditionParamId.isNotEmpty())
    {
        nbundle::dsp::setParamPlain(processor.getState(), auditionParamId.toRawUTF8(), auditionSavedPlain);
        auditionActive = false;
        auditionParamId.clear();
    }
}

void NDelayAudioProcessorEditor::updateHoverAndAudition()
{
    const auto mouseScreen = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt();
    const auto localPos    = getLocalPoint(nullptr, mouseScreen);
    auto* comp = getComponentAt(localPos);

    struct HelpEntry { const juce::Component* c; const char* paramId; float neutral; const char* desc; };
    const std::array<HelpEntry, 26> entries {{
        { &multiplyBtn,        nullptr, 0.0f, "DELAY MULTIPLY (1X-8X): Doubles delay time & darkens bandwidth (12k->1.5k); drops frozen loop by octaves" },
        { &delayAdjustSlider,  NDelay::params::delayAdjust, 1.0f, "DELAY ADJUST (0.5x-1.5x): Smooth varispeed bend for both taps & frozen loop" },
        { &primeStepsBtn,      nullptr, 0.0f, "PRIME STEPS: Snaps delay times to prime-number ms to prevent comb stacking" },
        { &routingAlgoBtn,     nullptr, 0.0f, "ROUTING ALGO: Parallel, Classic (summed), Reverb (sustained), Series (A->B), Ping-Pong, Criss-X" },
        { &fbLinkBtn,          nullptr, 0.0f, "FB LINK: Unlink to dial independent Feedback L and Feedback R" },
        { &cleanFirstBtn,      nullptr, 0.0f, "CLEAN 1ST TAP: Filters & saturates only recirculated repeats, leaving the first echo clean" },
        { &phaseInvBtn,        nullptr, 0.0f, "PHASE INVERT: Flip polarity of Dry Input, Tap L, or Tap R (tunable comb filter)" },
        { &modShapeBtn,        nullptr, 0.0f, "VCO SHAPE: Sine, Triangle, Ramp (tape sag), or soft-edged Square" },
        { &modSyncBtn,         nullptr, 0.0f, "VCO SYNC: Locks modulation rate and phase to DAW transport" },
        { &modRateSlider,      NDelay::params::modRate, 0.65f, "VCO RATE (0.05-256 Hz): LFO modulation up to audio-rate ring-mod textures" },
        { &modDepthSlider,     NDelay::params::modDepth, 0.0f, "VCO DEPTH: Delay time modulation depth (also bends pitch of frozen loop)" },
        { &extScModeBtn,       nullptr, 0.0f, "SIDECHAIN MODE: Route Ext SC to Ducking detector or directly into Delay Input (AUX IN)" },
        { &panLSlider,         NDelay::params::panL, -100.0f, "TAP L PAN: Independent stereo placement of Tap L" },
        { &panRSlider,         NDelay::params::panR,  100.0f, "TAP R PAN: Independent stereo placement of Tap R" },
        { &muteLBtn,           nullptr, 0.0f, "MUTE L: Output fader-pull gate for Tap L while feedback keeps running" },
        { &muteRBtn,           nullptr, 0.0f, "MUTE R: Output fader-pull gate for Tap R while feedback keeps running" },
        { &bypassKeepBtn,      nullptr, 0.0f, "BYPASS TAIL: Keep delay running in background while bypassed, or clear buffer" },
        { &loopMuteBtn,        nullptr, 0.0f, "LOOP MUTE / SILENT OVERDUB: Mutes frozen loop while secretly recording new audio; release to swap loop" },
        { &loopRevBtn,         nullptr, 0.0f, "REVERSE: Click-free backwards playback of frozen loop & TRIG pad" },
        { &loopSnapBtn,        nullptr, 0.0f, "PITCH SNAP: Continuous tape glide vs instant whole-semitone steps" },
        { &trigPadBtn,         nullptr, 0.0f, "TRIG PAD: Fires trimmed loop capture as a one-shot (also playable via MIDI C2-C4)" },
        { &trigSoloBtn,        nullptr, 0.0f, "LAYER / SOLO: Layer TRIG pad over cycling loop, or duck delay taps while pad sounds" },
        { &trigFxBtn,          nullptr, 0.0f, "PAD FX SEND: Routes TRIG pad one-shot back into the live delay engine" },
        { &loopPitchSlider,    NDelay::params::loopPitch, 0.0f, "LOOP PITCH (-12..+12 st): Lo-fi varispeed pitch for frozen loop & TRIG pad" },
        { &feedbackSlider,     NDelay::params::feedback, 0.0f, "FEEDBACK: Recirculation amount (0-110% with safety limiter)" },
        { &driveSlider,        NDelay::params::drive, 0.0f, "DRIVE: ADAA1 tanh saturation inside the feedback path" }
    }};

    const HelpEntry* hit = nullptr;
    for (const auto& e : entries)
    {
        if (comp == e.c)
        {
            hit = &e;
            break;
        }
    }

    const auto mods = juce::ModifierKeys::currentModifiers;
    const bool auditionHeld = mods.isCommandDown() && mods.isAltDown();

    if (hit != nullptr)
    {
        helpStripText = hit->desc;
        if (auditionHeld && hit->paramId != nullptr)
        {
            if (!auditionActive || auditionParamId != hit->paramId)
            {
                restoreAudition();
                auditionParamId = hit->paramId;
                auditionSavedPlain = nbundle::dsp::loadFloat(processor.getState(), hit->paramId, hit->neutral);
                nbundle::dsp::setParamPlain(processor.getState(), hit->paramId, hit->neutral);
                auditionActive = true;
            }
            helpStripText = juce::String("[HOVER AUDITION NEUTRAL]  ") + hit->desc;
        }
        else if (auditionActive)
        {
            restoreAudition();
        }
    }
    else
    {
        if (auditionActive)
            restoreAudition();
        helpStripText = "Hover any control for details  |  Cmd+Opt Hover: Audition Neutral  |  MIDI C2-C4: Play Loop  |  CC64: Freeze";
    }
}

void NDelayAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inPeakL, currentMeters.inPeakR,
                          currentMeters.outPeakL, currentMeters.outPeakR,
                          currentMeters.duckGrDb, true);
    refreshControlStates();
    updateHoverAndAudition();

    // Only repaint readout cards & help strip when a displayed value, mode, or help string changes
    uint64_t hash = 14695981039346656037ULL;
    auto mixVal = [&](double v) {
        const auto bits = static_cast<uint64_t>(std::llround(v * 1000.0));
        hash ^= bits;
        hash *= 1099511628211ULL;
    };
    mixVal(currentMeters.mode);
    mixVal(currentMeters.bpm);
    mixVal(currentMeters.loopLengthMs);
    mixVal(currentMeters.loopPitchSt);
    mixVal(currentMeters.freezeActive ? 1.0 : 0.0);
    mixVal(currentMeters.killDryActive ? 1.0 : 0.0);
    mixVal(currentMeters.syncActive ? 1.0 : 0.0);
    mixVal(currentMeters.msModeActive ? 1.0 : 0.0);
    mixVal(currentMeters.modSyncActive ? 1.0 : 0.0);
    mixVal(loopPitchSlider.getValue());
    mixVal(loopTuneSlider.getValue());
    mixVal(trigGainSlider.getValue());
    mixVal(loopTrimStartSlider.getValue());
    mixVal(loopTrimEndSlider.getValue());
    mixVal(tapWarpSlider.getValue());
    mixVal(filterQSlider.getValue());
    mixVal(envToLpfSlider.getValue());
    mixVal(timeLSlider.getValue());
    mixVal(timeRSlider.getValue());
    mixVal(divLSlider.getValue());
    mixVal(divRSlider.getValue());
    mixVal(offsetSlider.getValue());
    mixVal(delayAdjustSlider.getValue());
    mixVal(feedbackSlider.getValue());
    mixVal(fbRSlider.getValue());
    mixVal(crossFbSlider.getValue());
    mixVal(driveSlider.getValue());
    mixVal(hpfSlider.getValue());
    mixVal(lpfSlider.getValue());
    mixVal(diffusionSlider.getValue());
    mixVal(modRateSlider.getValue());
    mixVal(modDivSlider.getValue());
    mixVal(modDepthSlider.getValue());
    mixVal(duckSlider.getValue());
    mixVal(duckThrSlider.getValue());
    mixVal(duckRelSlider.getValue());
    mixVal(panLSlider.getValue());
    mixVal(panRSlider.getValue());
    mixVal(widthSlider.getValue());
    mixVal(mixSlider.getValue());
    mixVal(outputSlider.getValue());
    mixVal(auditionActive ? 1.0 : 0.0);
    mixVal(static_cast<double>(helpStripText.hashCode64()));

    if (hash != lastReadoutHash)
    {
        lastReadoutHash = hash;
        repaint(0, looperCardRect.getY(), kBaseWidth, kBaseHeight - looperCardRect.getY());
    }
}

void NDelayAudioProcessorEditor::resized()
{
    // Top Header Bar (y = 0..48, width = 1080)
    powerBtn.setBounds(124, 11, 28, 26);

    prevPresetBtn.setBounds(164, 11, 24, 26);
    presetDisplay.setBounds(191, 11, 439, 26);
    nextPresetBtn.setBounds(633, 11, 24, 26);
    savePresetBtn.setBounds(663, 11, 48, 26);

    slotABtn.setBounds(723, 11, 26, 26);
    copyABBtn.setBounds(751, 11, 22, 26);
    slotBBtn.setBounds(775, 11, 26, 26);

    undoBtn.setBounds(813, 11, 50, 26);
    redoBtn.setBounds(866, 11, 50, 26);

    freezeBtn.setBounds(928, 11, 76, 26);
    scaleBtn.setBounds(1014, 11, 52, 26);

    // Upper Deck: OLED Visualizer + MeterBridge (y = 56..250)
    if (oledDisplay)
        oledDisplay->setBounds(14, 56, 954, 194);
    meterBridge.setBounds(978, 56, 88, 194);

    // Performance Strip: LOOPER & SAMPLER (y = 258..334, h = 76)
    looperCardRect = { 14, 258, 1052, 76 };
    throwModeBtn.setBounds(looperCardRect.getRight() - 472, looperCardRect.getY() + 6, 54, 18);
    throwHoldBtn.setBounds(looperCardRect.getRight() - 414, looperCardRect.getY() + 6, 52, 18);
    tapeBrakeBtn.setBounds(looperCardRect.getRight() - 354, looperCardRect.getY() + 6, 56, 18);
    gridLockBtn.setBounds(looperCardRect.getRight() - 284,  looperCardRect.getY() + 6, 46, 18);
    gridDivBtn.setBounds(looperCardRect.getRight() - 234, looperCardRect.getY() + 6, 38, 18);
    loopCutRelBtn.setBounds(looperCardRect.getRight() - 190, looperCardRect.getY() + 6, 56, 18);
    loadLoopBtn.setBounds(looperCardRect.getRight() - 128, looperCardRect.getY() + 6, 52, 18);
    saveLoopBtn.setBounds(looperCardRect.getRight() - 72, looperCardRect.getY() + 6, 62, 18);

    const int ly = looperCardRect.getY() + 36;
    loopMuteBtn.setBounds(24,  ly, 54, 26);
    loopRevBtn.setBounds(82,   ly, 42, 26);
    loopSnapBtn.setBounds(128, ly, 46, 26);
    trigPadBtn.setBounds(180,  ly, 88, 26);
    trigSoloBtn.setBounds(272, ly, 50, 26);
    trigFxBtn.setBounds(326,   ly, 34, 26);

    loopPitchSlider.setBounds(374,     ly + 2, 146, 22);
    loopTuneSlider.setBounds(530,      ly + 2, 96,  22);
    trigGainSlider.setBounds(636,      ly + 2, 92,  22);
    loopTrimStartSlider.setBounds(738, ly + 2, 90,  22);
    loopTrimEndSlider.setBounds(836,   ly + 2, 90,  22);

    // Lower Deck: 4 Module Cards (y = 342..638, h = 296)
    modeTimeCardRect     = { 14,  342, 314, 296 };
    feedbackToneCardRect = { 338, 342, 242, 296 };
    modDuckCardRect      = { 590, 342, 242, 296 };
    outputMixCardRect    = { 842, 342, 224, 296 };
    helpStripRect        = { 14,  644, 1052, 20 };

    auto placeKnob = [](juce::Slider& s, int cx, int topY, int sz = 52)
    {
        s.setBounds(cx - sz / 2, topY, sz, sz);
    };

    // Card 1: MODE & TIME
    primeStepsBtn.setBounds(modeTimeCardRect.getRight() - 208, modeTimeCardRect.getY() + 6, 48, 18);
    tapPatternBtn.setBounds(modeTimeCardRect.getRight() - 156, modeTimeCardRect.getY() + 6, 76, 18);
    timeModeBtn.setBounds(modeTimeCardRect.getRight() - 76,    modeTimeCardRect.getY() + 6, 66, 18);

    constexpr std::array<int, 5> modeW { 48, 44, 62, 76, 48 };
    int mx = modeTimeCardRect.getX() + 10;
    for (int i = 0; i < NDelay::params::kModeCount; ++i)
    {
        modeBtns[static_cast<size_t>(i)].setBounds(mx, 374, modeW[static_cast<size_t>(i)], 24);
        mx += modeW[static_cast<size_t>(i)] + 4;
    }

    syncBtn.setBounds(modeTimeCardRect.getX() + 10,     404, 48, 22);
    linkBtn.setBounds(modeTimeCardRect.getX() + 62,     404, 46, 22);
    pingPongBtn.setBounds(modeTimeCardRect.getX() + 112, 404, 60, 22);
    tapBtn.setBounds(modeTimeCardRect.getX() + 176,     404, 40, 22);
    multiplyBtn.setBounds(modeTimeCardRect.getX() + 220, 404, 38, 22);

    placeKnob(timeLSlider,       56,  456, 50);
    placeKnob(divLSlider,        56,  456, 50);
    placeKnob(timeRSlider,       130, 456, 50);
    placeKnob(divRSlider,        130, 456, 50);
    placeKnob(offsetSlider,      204, 456, 50);
    placeKnob(delayAdjustSlider, 278, 456, 50);

    liveRevBtn.setBounds(modeTimeCardRect.getX() + 10,   564, 66, 22);
    sendShapeBtn.setBounds(modeTimeCardRect.getX() + 80, 564, 70, 22);
    tapWarpSlider.setBounds(modeTimeCardRect.getX() + 158, 567, 146, 18);

    // Card 2: FEEDBACK & TONE
    routingAlgoBtn.setBounds(feedbackToneCardRect.getRight() - 154, feedbackToneCardRect.getY() + 6, 70, 18);
    pitchFbBtn.setBounds(feedbackToneCardRect.getRight() - 80,      feedbackToneCardRect.getY() + 6, 70, 18);

    fbLinkBtn.setBounds(feedbackToneCardRect.getX() + 10,     374, 58, 20);
    cleanFirstBtn.setBounds(feedbackToneCardRect.getX() + 72, 374, 74, 20);
    phaseInvBtn.setBounds(feedbackToneCardRect.getX() + 150,  374, 82, 20);

    placeKnob(feedbackSlider,  382, 416, 46);
    placeKnob(crossFbSlider,   459, 416, 46);
    placeKnob(fbRSlider,       459, 416, 46);
    placeKnob(driveSlider,     536, 416, 46);
    placeKnob(hpfSlider,       382, 514, 46);
    placeKnob(lpfSlider,       459, 514, 46);
    placeKnob(diffusionSlider, 536, 514, 46);
    filterQSlider.setBounds(feedbackToneCardRect.getX() + 12, 608, feedbackToneCardRect.getWidth() - 24, 18);

    // Card 3: MOD & DUCKING
    extScBtn.setBounds(modDuckCardRect.getRight() - 134,     modDuckCardRect.getY() + 6, 56, 18);
    extScModeBtn.setBounds(modDuckCardRect.getRight() - 74,  modDuckCardRect.getY() + 6, 64, 18);

    modShapeBtn.setBounds(modDuckCardRect.getX() + 10,  374, 118, 20);
    modSyncBtn.setBounds(modDuckCardRect.getX() + 132,  374, 100, 20);

    placeKnob(modRateSlider,  654, 414, 50);
    placeKnob(modDivSlider,   654, 414, 50);
    placeKnob(modDepthSlider, 768, 414, 50);
    placeKnob(duckSlider,     634, 514, 46);
    placeKnob(duckThrSlider,  711, 514, 46);
    placeKnob(duckRelSlider,  788, 514, 46);
    envToLpfSlider.setBounds(modDuckCardRect.getX() + 12, 608, modDuckCardRect.getWidth() - 24, 18);

    // Card 4: OUTPUT & MIX
    bypassKeepBtn.setBounds(outputMixCardRect.getRight() - 102, outputMixCardRect.getY() + 6, 44, 18);
    msModeBtn.setBounds(outputMixCardRect.getRight() - 54,      outputMixCardRect.getY() + 6, 44, 18);

    muteLBtn.setBounds(outputMixCardRect.getX() + 10,   374, 50, 20);
    muteRBtn.setBounds(outputMixCardRect.getX() + 64,   374, 50, 20);
    killDryBtn.setBounds(outputMixCardRect.getX() + 118, 374, 46, 20);
    mixLockBtn.setBounds(outputMixCardRect.getX() + 168, 374, 46, 20);

    placeKnob(panLSlider,   882,  424, 46);
    placeKnob(panRSlider,   954,  424, 46);
    placeKnob(widthSlider,  1026, 424, 46);
    placeKnob(mixSlider,    904,  532, 54);
    placeKnob(outputSlider, 1004, 532, 54);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseWidth, kBaseHeight);
}

void NDelayAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Top Header Bar background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseWidth, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(48, 0.0f, static_cast<float>(kBaseWidth));

    // Brand badge
    drawBrandBadge(g, { 14, 5, 100, 38 }, "nDelay", "STUDIO DELAY");

    // Performance Looper Strip + 4 Lower Module Cards
    nbundle::drawCard(g, looperCardRect,       "LOOPER & SAMPLER", kCyan);
    nbundle::drawCard(g, modeTimeCardRect,     "MODE & TIME",      kGold);
    nbundle::drawCard(g, feedbackToneCardRect, "FB & TONE",        kCoral);
    nbundle::drawCard(g, modDuckCardRect,      "MOD & DUCKING",    kModAccent);
    nbundle::drawCard(g, outputMixCardRect,    "OUTPUT & MIX",     kEmerald);

    auto& state = processor.getState();
    const bool syncOn    = nbundle::dsp::loadBool(state, NDelay::params::sync, false);
    const bool linkOn    = nbundle::dsp::loadBool(state, NDelay::params::link, true);
    const bool fbLinkOn  = nbundle::dsp::loadBool(state, NDelay::params::fbLink, true);
    const bool modSyncOn = nbundle::dsp::loadBool(state, NDelay::params::modSync, false);
    const int  modeIdx   = juce::jlimit(0, NDelay::params::kModeCount - 1, currentMeters.mode);

    // Looper strip slider labels & values
    auto drawMiniSliderText = [&](const juce::Slider& s, const juce::String& label, const juce::String& val)
    {
        const auto b = s.getBounds();
        g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(label, b.getX(), b.getY() - 10, b.getWidth() / 2 + 8, 10, juce::Justification::left);
        g.setColour(kTextMain);
        g.drawText(val, b.getCentreX() - 4, b.getY() - 10, b.getWidth() / 2 + 4, 10, juce::Justification::right);
    };

    drawMiniSliderText(loopPitchSlider,     "PITCH",  fmtSemitones(loopPitchSlider.getValue()));
    drawMiniSliderText(loopTuneSlider,      "TUNE",   fmtCents(loopTuneSlider.getValue()));
    drawMiniSliderText(trigGainSlider,      "PAD",    nbundle::fmtDb(trigGainSlider.getValue(), true));
    drawMiniSliderText(loopTrimStartSlider, "TRIM S", juce::String(static_cast<int>(std::lround(loopTrimStartSlider.getValue() * 100.0))) + "%");
    drawMiniSliderText(loopTrimEndSlider,   "TRIM E", juce::String(static_cast<int>(std::lround(loopTrimEndSlider.getValue() * 100.0))) + "%");
    drawMiniSliderText(tapWarpSlider,       "TAP WARP", fmtOffsetPct(tapWarpSlider.getValue()));
    drawMiniSliderText(filterQSlider,       "FILTER RESONANCE", "Q " + juce::String(filterQSlider.getValue(), 2));
    drawMiniSliderText(envToLpfSlider,      "ENV -> LPF", fmtOffsetPct(envToLpfSlider.getValue()));

    // Loop Length + Tuning Strobe pill on right of Looper card
    {
        const auto pill = juce::Rectangle<float>(938.0f, static_cast<float>(looperCardRect.getY() + 34), 118.0f, 30.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(pill, 4.0f);
        g.setColour(currentMeters.freezeActive ? kCyan.withAlpha(0.7f) : kCardBorder);
        g.drawRoundedRectangle(pill, 4.0f, 0.9f);

        // Tuning strobe dot (emerald = exact semitone, amber = detuned)
        const float pitchFrac = std::abs(currentMeters.loopPitchSt - std::round(currentMeters.loopPitchSt));
        const bool inTune = (pitchFrac < 0.03f);
        g.setColour(inTune ? kEmerald : kAmber);
        g.fillEllipse(pill.getX() + 8.0f, pill.getCentreY() - 3.5f, 7.0f, 7.0f);

        g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("LOOP LEN", juce::roundToInt(pill.getX() + 20.0f), juce::roundToInt(pill.getY() + 3.0f), 90, 10, juce::Justification::left);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(currentMeters.freezeActive ? kCyan : kTextMain);
        g.drawText(nbundle::fmtMs(currentMeters.loopLengthMs),
                   juce::roundToInt(pill.getX() + 20.0f), juce::roundToInt(pill.getY() + 14.0f), 90, 13, juce::Justification::left);
    }

    // Subtle BPM readout inside Card 1 Row 2
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText(juce::String(static_cast<int>(std::round(currentMeters.bpm))) + " BPM",
               modeTimeCardRect.getX() + 262, 404, 42, 22, juce::Justification::centredRight);

    // Bottom mode description pill in Card 1
    {
        const auto descArea = juce::Rectangle<int>(modeTimeCardRect.getX() + 10, modeTimeCardRect.getBottom() - 30,
                                                   modeTimeCardRect.getWidth() - 20, 20);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(descArea.toFloat(), 4.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(descArea.toFloat().reduced(0.5f), 4.0f, 0.8f);
        g.setFont(juce::Font(juce::FontOptions(9.0f)));
        g.setColour(kTextMuted);
        g.drawFittedText(NDelay::params::kModeDescriptions[static_cast<size_t>(modeIdx)],
                         descArea.reduced(6, 0), juce::Justification::centred, 1, 0.82f);
    }

    // Card 1: MODE & TIME readouts
    const bool msOn = nbundle::dsp::loadBool(state, NDelay::params::msMode, false);
    const juce::String lblA = msOn ? "TIME M" : "TIME L";
    const juce::String lblB = msOn ? (linkOn ? "TIME S" : "TIME S") : (linkOn ? "TIME R" : "TIME R");
    if (syncOn)
    {
        const int dL = juce::jlimit(0, NDelay::params::kNoteDivCount - 1, static_cast<int>(std::lround(divLSlider.getValue())));
        const int dR = linkOn ? dL : juce::jlimit(0, NDelay::params::kNoteDivCount - 1, static_cast<int>(std::lround(divRSlider.getValue())));
        nbundle::drawKnobReadout(g, divLSlider, lblA, nbundle::dsp::kSyncDivNames[static_cast<size_t>(dL)]);
        nbundle::drawKnobReadout(g, divRSlider, lblB, nbundle::dsp::kSyncDivNames[static_cast<size_t>(dR)]);
    }
    else
    {
        nbundle::drawKnobReadout(g, timeLSlider, lblA, nbundle::fmtMs(timeLSlider.getValue()));
        nbundle::drawKnobReadout(g, timeRSlider, lblB, nbundle::fmtMs(linkOn ? timeLSlider.getValue() : timeRSlider.getValue()));
    }
    nbundle::drawKnobReadout(g, offsetSlider,      "OFFSET", fmtOffsetPct(offsetSlider.getValue()));
    nbundle::drawKnobReadout(g, delayAdjustSlider, "ADJUST", juce::String(delayAdjustSlider.getValue(), 2) + "x");

    // Card 2: FEEDBACK & TONE readouts
    nbundle::drawKnobReadout(g, feedbackSlider,  fbLinkOn ? "FEEDBACK" : "FB L", nbundle::fmtPct(feedbackSlider.getValue()));
    if (fbLinkOn)
        nbundle::drawKnobReadout(g, crossFbSlider, "CROSS FB", nbundle::fmtPct(crossFbSlider.getValue()));
    else
        nbundle::drawKnobReadout(g, fbRSlider,     "FB R",     nbundle::fmtPct(fbRSlider.getValue()));
    nbundle::drawKnobReadout(g, driveSlider,     "DRIVE",   nbundle::fmtPct(driveSlider.getValue()));
    nbundle::drawKnobReadout(g, hpfSlider,       "HPF",     nbundle::fmtFreq(hpfSlider.getValue()));
    nbundle::drawKnobReadout(g, lpfSlider,       "LPF",     nbundle::fmtFreq(lpfSlider.getValue()));
    nbundle::drawKnobReadout(g, diffusionSlider, "DIFFUSE", nbundle::fmtPct(diffusionSlider.getValue()));

    // Card 3: MOD & DUCKING readouts
    if (modSyncOn)
    {
        const int md = juce::jlimit(0, NDelay::params::kNoteDivCount - 1, static_cast<int>(std::lround(modDivSlider.getValue())));
        nbundle::drawKnobReadout(g, modDivSlider, "VCO DIV", nbundle::dsp::kSyncDivNames[static_cast<size_t>(md)]);
    }
    else
    {
        nbundle::drawKnobReadout(g, modRateSlider, "VCO RATE", fmtHzRate(modRateSlider.getValue()));
    }
    nbundle::drawKnobReadout(g, modDepthSlider, "VCO DEPTH", nbundle::fmtPct(modDepthSlider.getValue()));
    nbundle::drawKnobReadout(g, duckSlider,     "DUCK",      nbundle::fmtPct(duckSlider.getValue()));
    nbundle::drawKnobReadout(g, duckThrSlider,  "DUCK THR",  nbundle::fmtDb(duckThrSlider.getValue(), false));
    nbundle::drawKnobReadout(g, duckRelSlider,  "DUCK REL",  nbundle::fmtMs(duckRelSlider.getValue()));

    // Card 4: OUTPUT & MIX readouts
    nbundle::drawKnobReadout(g, panLSlider,   "PAN L",  fmtPan(panLSlider.getValue()));
    nbundle::drawKnobReadout(g, panRSlider,   "PAN R",  fmtPan(panRSlider.getValue()));
    nbundle::drawKnobReadout(g, widthSlider,  "WIDTH",  nbundle::fmtPct(widthSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,    "MIX",    currentMeters.killDryActive ? "100% WET" : nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider, "OUTPUT", nbundle::fmtDb(outputSlider.getValue(), true));

    // Bottom Help Strip
    {
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(helpStripRect.toFloat(), 4.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(helpStripRect.toFloat().reduced(0.5f), 4.0f, 0.8f);
        g.setFont(juce::Font(juce::FontOptions(9.0f)));
        g.setColour(auditionActive ? kGold : kTextMuted);
        g.drawFittedText(helpStripText, helpStripRect.reduced(10, 0), juce::Justification::centredLeft, 1, 0.88f);
    }
}

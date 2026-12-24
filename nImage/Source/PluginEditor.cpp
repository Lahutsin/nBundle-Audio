#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseW = 980;
constexpr int kBaseH = 560;
constexpr std::array<float, 4> kScaleFactors { 0.75f, 1.00f, 1.25f, 1.50f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };
} // namespace

// ============================================================================
// ImageOledDisplay: Goniometer / Lissajous + 3-Band Width & Correlation
// ============================================================================
ImageOledDisplay::ImageOledDisplay(NImageAudioProcessor& proc)
    : processor(proc)
{
}

void ImageOledDisplay::updateData(const NImage::MeterSnapshot& meters)
{
    latestMeters = meters;
    repaint();
}

juce::Rectangle<float> ImageOledDisplay::getXoverStripBounds() const noexcept
{
    return { 264.0f, 30.0f, static_cast<float>(getWidth()) - 276.0f, 40.0f };
}

float ImageOledDisplay::freqToX(float hz, juce::Rectangle<float> r) const noexcept
{
    constexpr float kMinF = 20.0f;
    constexpr float kMaxF = 20000.0f;
    const float clamped = std::clamp(hz, kMinF, kMaxF);
    const float norm = std::log10(clamped / kMinF) / std::log10(kMaxF / kMinF);
    return r.getX() + norm * r.getWidth();
}

float ImageOledDisplay::xToFreq(float x, juce::Rectangle<float> r) const noexcept
{
    constexpr float kMinF = 20.0f;
    constexpr float kMaxF = 20000.0f;
    const float norm = std::clamp((x - r.getX()) / std::max(1.0f, r.getWidth()), 0.0f, 1.0f);
    return kMinF * std::pow(kMaxF / kMinF, norm);
}

ImageOledDisplay::DragTarget ImageOledDisplay::hitTestHandle(juce::Point<float> pos) const noexcept
{
    const auto strip = getXoverStripBounds();
    if (!strip.expanded(6.0f, 4.0f).contains(pos))
        return DragTarget::None;

    const float xoverLow = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kXoverLow, 200.0f);
    const float xoverHigh = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kXoverHigh, 2800.0f);
    const float xLow = freqToX(xoverLow, strip);
    const float xHigh = freqToX(xoverHigh, strip);
    const float dLow = std::abs(pos.x - xLow);
    const float dHigh = std::abs(pos.x - xHigh);

    if (dLow <= 14.0f || dHigh <= 14.0f)
        return (dLow <= dHigh) ? DragTarget::XoverLow : DragTarget::XoverHigh;
    return DragTarget::None;
}

void ImageOledDisplay::applyDragFreq(float mouseX)
{
    const auto strip = getXoverStripBounds();
    const float rawFreq = xToFreq(mouseX, strip);
    if (dragTarget == DragTarget::XoverLow)
    {
        if (auto* p = processor.getState().getParameter(NImage::params::kXoverLow))
            p->setValueNotifyingHost(p->convertTo0to1(std::clamp(rawFreq, 60.0f, 500.0f)));
    }
    else if (dragTarget == DragTarget::XoverHigh)
    {
        if (auto* p = processor.getState().getParameter(NImage::params::kXoverHigh))
            p->setValueNotifyingHost(p->convertTo0to1(std::clamp(rawFreq, 1000.0f, 8000.0f)));
    }
}

void ImageOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const auto hit = hitTestHandle(e.position);
    if (hit != hoverTarget)
    {
        hoverTarget = hit;
        setMouseCursor(hoverTarget != DragTarget::None ? juce::MouseCursor::LeftRightResizeCursor
                                                       : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void ImageOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (hoverTarget != DragTarget::None && dragTarget == DragTarget::None)
    {
        hoverTarget = DragTarget::None;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void ImageOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto strip = getXoverStripBounds();
    auto hit = hitTestHandle(e.position);
    if (hit == DragTarget::None && strip.contains(e.position))
    {
        const float xoverLow = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kXoverLow, 200.0f);
        const float xoverHigh = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kXoverHigh, 2800.0f);
        const float dLow = std::abs(e.position.x - freqToX(xoverLow, strip));
        const float dHigh = std::abs(e.position.x - freqToX(xoverHigh, strip));
        hit = (dLow <= dHigh) ? DragTarget::XoverLow : DragTarget::XoverHigh;
    }

    dragTarget = hit;
    if (dragTarget == DragTarget::XoverLow)
    {
        if (auto* p = processor.getState().getParameter(NImage::params::kXoverLow))
            p->beginChangeGesture();
        applyDragFreq(e.position.x);
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        repaint();
    }
    else if (dragTarget == DragTarget::XoverHigh)
    {
        if (auto* p = processor.getState().getParameter(NImage::params::kXoverHigh))
            p->beginChangeGesture();
        applyDragFreq(e.position.x);
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        repaint();
    }
}

void ImageOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (dragTarget != DragTarget::None)
    {
        applyDragFreq(e.position.x);
        repaint();
    }
}

void ImageOledDisplay::mouseUp(const juce::MouseEvent&)
{
    if (dragTarget == DragTarget::XoverLow)
    {
        if (auto* p = processor.getState().getParameter(NImage::params::kXoverLow))
            p->endChangeGesture();
    }
    else if (dragTarget == DragTarget::XoverHigh)
    {
        if (auto* p = processor.getState().getParameter(NImage::params::kXoverHigh))
            p->endChangeGesture();
    }
    dragTarget = DragTarget::None;
    setMouseCursor(hoverTarget != DragTarget::None ? juce::MouseCursor::LeftRightResizeCursor
                                                   : juce::MouseCursor::NormalCursor);
    repaint();
}

void ImageOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();

    // Recessed OLED well
    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.15f), b.getX(), b.getY(),
                                           kSurfaceWell.brighter(0.04f), b.getX(), b.getBottom(), false));
    g.fillRoundedRectangle(b, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(b.reduced(0.5f), 7.0f, 1.0f);

    // Subtle CRT/OLED scanline grid
    g.setColour(juce::Colour(0xff181d26).withAlpha(0.55f));
    for (int y = 24; y < getHeight() - 8; y += 24)
        g.drawHorizontalLine(y, 10.0f, b.getWidth() - 10.0f);

    // Left Section: Goniometer / Lissajous Vectorscope
    const juce::Rectangle<float> gonioArea(12.0f, 10.0f, 240.0f, b.getHeight() - 20.0f);
    g.setColour(juce::Colour(0xff07090c));
    g.fillRoundedRectangle(gonioArea, 5.0f);
    g.setColour(kCardBorder.withAlpha(0.7f));
    g.drawRoundedRectangle(gonioArea, 5.0f, 1.0f);

    const auto gc = gonioArea.getCentre();
    const float gr = std::min(gonioArea.getWidth(), gonioArea.getHeight()) * 0.40f;

    // Polar rings & L/R/M/S axes
    g.setColour(kCardBorder.withAlpha(0.55f));
    g.drawEllipse(gc.x - gr, gc.y - gr, gr * 2.0f, gr * 2.0f, 0.8f);
    g.drawEllipse(gc.x - gr * 0.5f, gc.y - gr * 0.5f, gr, gr, 0.6f);

    const float diag = gr * 0.7071f;
    g.drawLine(gc.x - diag, gc.y + diag, gc.x + diag, gc.y - diag, 0.8f); // L axis
    g.drawLine(gc.x - diag, gc.y - diag, gc.x + diag, gc.y + diag, 0.8f); // R axis
    g.setColour(kCardBorder.withAlpha(0.35f));
    g.drawLine(gc.x, gc.y - gr, gc.x, gc.y + gr, 0.7f); // M axis
    g.drawLine(gc.x - gr, gc.y, gc.x + gr, gc.y, 0.7f); // S axis

    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kTextDim);
    g.drawText("L", static_cast<int>(gc.x - diag - 14), static_cast<int>(gc.y - diag - 12), 14, 12, juce::Justification::centred);
    g.drawText("R", static_cast<int>(gc.x + diag + 2),  static_cast<int>(gc.y - diag - 12), 14, 12, juce::Justification::centred);
    g.drawText("M", static_cast<int>(gc.x - 8),         static_cast<int>(gc.y - gr - 13),   16, 12, juce::Justification::centred);
    g.drawText("S", static_cast<int>(gc.x + gr + 3),    static_cast<int>(gc.y - 6),         12, 12, juce::Justification::centred);

    // Plot Goniometer Lissajous points oldest -> newest using distance to gonioWriteIdx
    const int nGonio = NImage::MeterSnapshot::kGoniometerPoints;
    const int writeIdx = ((latestMeters.gonioWriteIdx % nGonio) + nGonio) % nGonio;
    for (int step = 0; step < nGonio; ++step)
    {
        const int idx = (writeIdx + step) % nGonio;
        const float gx = latestMeters.gonioX[static_cast<size_t>(idx)];
        const float gy = latestMeters.gonioY[static_cast<size_t>(idx)];
        const float px = gc.x + std::clamp(gx, -1.1f, 1.1f) * gr * 0.92f;
        const float py = gc.y - std::clamp(gy, -1.1f, 1.1f) * gr * 0.92f;
        const float age = static_cast<float>((idx - writeIdx + nGonio) % nGonio) / static_cast<float>(nGonio - 1);
        g.setColour(kGold.withAlpha(0.22f + 0.65f * age));
        g.fillEllipse(px - 1.5f, py - 1.5f, 3.0f, 3.0f);
    }

    // Overall correlation pill in Goniometer header
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("GONIOMETER", static_cast<int>(gonioArea.getX() + 8), static_cast<int>(gonioArea.getY() + 5), 90, 12, juce::Justification::centredLeft);
    const float ovCorr = latestMeters.overallCorr;
    g.setColour(ovCorr >= 0.0f ? kEmerald : kRedAlert);
    g.drawText((ovCorr >= 0.0f ? "+" : "") + juce::String(ovCorr, 2),
               static_cast<int>(gonioArea.getRight() - 48), static_cast<int>(gonioArea.getY() + 5), 40, 12, juce::Justification::centredRight);

    // Right Section: 3-Band Width History & Correlation Meters
    const juce::Rectangle<float> rightArea(264.0f, 10.0f, b.getWidth() - 276.0f, b.getHeight() - 20.0f);
    const float xoverLow = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kXoverLow, 200.0f);
    const float xoverHigh = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kXoverHigh, 2800.0f);
    const bool mmOn = nbundle::dsp::loadBool(processor.getState(), NImage::params::kMonoMaker, false);
    const float mmFreq = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kMonoMakerFreq, 100.0f);
    const bool monoCheckOn = nbundle::dsp::loadBool(processor.getState(), NImage::params::kMonoCheck, false);
    const int monModeRaw = std::clamp(nbundle::dsp::loadInt(processor.getState(), NImage::params::kMonitorMode, 0), 0, 5);
    const int effectiveMonMode = (monModeRaw == 0 && monoCheckOn) ? 1 : monModeRaw;
    const int corrGuardIdx = std::clamp(nbundle::dsp::loadInt(processor.getState(), NImage::params::kCorrGuard, 0), 0, 3);

    // Header row inside Right Section
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("3-BAND STEREO WIDTH & PHASE CORRELATION",
               static_cast<int>(rightArea.getX()), static_cast<int>(rightArea.getY() + 2), 245, 14, juce::Justification::centredLeft);

    if (effectiveMonMode != 0)
    {
        static const char* kMonBadges[6] = { "", "MONO CHECK", "SIDE ONLY", "LEFT ONLY", "RIGHT ONLY", "L-R SWAP" };
        const juce::Colour kMonCols[6] = { kGold, kRedAlert, juce::Colour(0xffc78cff), kSky, kSky, juce::Colour(0xfff0a038) };
        const juce::Rectangle<float> badge(rightArea.getX() + 248.0f, rightArea.getY() + 1.5f, 82.0f, 15.0f);
        g.setColour(kMonCols[effectiveMonMode]);
        g.fillRoundedRectangle(badge, 3.0f);
        g.setColour(effectiveMonMode == 1 ? juce::Colours::white : kBgObsidian);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.drawText(kMonBadges[effectiveMonMode], badge.toNearestInt(), juce::Justification::centred);
    }

    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    const juce::String xoverInfo = "XOVER: " + nbundle::fmtFreq(xoverLow) + " / " + nbundle::fmtFreq(xoverHigh)
        + (mmOn ? ("   |   MONO MAKER: " + nbundle::fmtFreq(mmFreq)) : "   |   MONO MAKER: OFF");
    g.setColour(kGold);
    g.drawText(xoverInfo, static_cast<int>(rightArea.getRight() - 270), static_cast<int>(rightArea.getY() + 2), 270, 14, juce::Justification::centredRight);

    // Interactive Crossover & Width Response Strip
    const auto xoverStrip = getXoverStripBounds();
    g.setColour(juce::Colour(0xff080a0e));
    g.fillRoundedRectangle(xoverStrip, 4.0f);
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawRoundedRectangle(xoverStrip, 4.0f, 1.0f);

    // 100% Width reference line
    const float refY = xoverStrip.getY() + xoverStrip.getHeight() * 0.5f;
    g.setColour(kCardBorder.withAlpha(0.45f));
    g.drawHorizontalLine(static_cast<int>(refY), xoverStrip.getX() + 2.0f, xoverStrip.getRight() - 2.0f);

    // Log-frequency grid
    const float gridFreqs[] = { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
    const char* gridLabels[] = { nullptr, "100", nullptr, nullptr, "1k", nullptr, nullptr, "10k" };
    g.setFont(juce::Font(juce::FontOptions(7.5f)));
    for (int i = 0; i < 8; ++i)
    {
        const float gx = freqToX(gridFreqs[i], xoverStrip);
        g.setColour(kCardBorder.withAlpha(0.35f));
        g.drawVerticalLine(static_cast<int>(gx), xoverStrip.getY() + 2.0f, xoverStrip.getBottom() - 2.0f);
        if (gridLabels[i] != nullptr)
        {
            g.setColour(kTextDim);
            g.drawText(gridLabels[i], static_cast<int>(gx + 2), static_cast<int>(xoverStrip.getBottom() - 11), 22, 10, juce::Justification::centredLeft);
        }
    }

    // Per-band width response regions
    const float xLow = freqToX(xoverLow, xoverStrip);
    const float xHigh = freqToX(xoverHigh, xoverStrip);
    const float bandLowW = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kLowWidth, 100.0f) / 200.0f;
    const float bandMidW = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kMidWidth, 100.0f) / 200.0f;
    const float bandHighW = nbundle::dsp::loadFloat(processor.getState(), NImage::params::kHighWidth, 100.0f) / 200.0f;

    auto drawBandFill = [&](float x0, float x1, float normW, juce::Colour col)
    {
        const float h = std::clamp(normW, 0.04f, 0.96f) * (xoverStrip.getHeight() - 4.0f);
        const juce::Rectangle<float> seg(x0, xoverStrip.getBottom() - 2.0f - h, std::max(1.0f, x1 - x0), h);
        g.setColour(col.withAlpha(0.16f));
        g.fillRect(seg);
        g.setColour(col.withAlpha(0.75f));
        g.drawHorizontalLine(static_cast<int>(seg.getY()), seg.getX(), seg.getRight());
    };
    drawBandFill(xoverStrip.getX() + 2.0f, xLow, bandLowW, kCoral);
    drawBandFill(xLow, xHigh, bandMidW, kSky);
    drawBandFill(xHigh, xoverStrip.getRight() - 2.0f, bandHighW, kEmerald);

    if (mmOn)
    {
        const float xMm = freqToX(mmFreq, xoverStrip);
        g.setColour(kGold.withAlpha(0.45f));
        g.drawVerticalLine(static_cast<int>(xMm), xoverStrip.getY() + 2.0f, xoverStrip.getBottom() - 2.0f);
    }

    // Draggable Crossover Handles
    auto drawXoverHandle = [&](float hx, const juce::String& label, bool active)
    {
        const juce::Colour col = active ? kGoldBright : kGold;
        g.setColour(col.withAlpha(active ? 0.95f : 0.80f));
        g.fillRect(hx - (active ? 1.0f : 0.75f), xoverStrip.getY() + 2.0f, active ? 2.0f : 1.5f, xoverStrip.getHeight() - 4.0f);
        const float cy = xoverStrip.getCentreY();
        const float r = active ? 5.0f : 4.0f;
        g.setColour(juce::Colour(0xff080a0e));
        g.fillEllipse(hx - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour(col);
        g.drawEllipse(hx - r, cy - r, r * 2.0f, r * 2.0f, 1.5f);

        g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
        g.setColour(col);
        g.drawText(label, static_cast<int>(hx + 6), static_cast<int>(xoverStrip.getY() + 3), 48, 11, juce::Justification::centredLeft);
    };
    drawXoverHandle(xLow, nbundle::fmtFreq(xoverLow), dragTarget == DragTarget::XoverLow || hoverTarget == DragTarget::XoverLow);
    drawXoverHandle(xHigh, nbundle::fmtFreq(xoverHigh), dragTarget == DragTarget::XoverHigh || hoverTarget == DragTarget::XoverHigh);

    // 3 Band Columns inside Right Section
    const float colGap = 10.0f;
    const float colW = (rightArea.getWidth() - 2.0f * colGap) / 3.0f;
    const float colTop = rightArea.getY() + 66.0f;
    const float colH = rightArea.getHeight() - 68.0f;

    const char* bandNames[3] = { "LOW BAND", "MID BAND", "HIGH BAND" };
    const juce::Colour bandCols[3] = { kCoral, kSky, kEmerald };
    const char* widthIds[3] = { NImage::params::kLowWidth, NImage::params::kMidWidth, NImage::params::kHighWidth };

    for (int band = 0; band < 3; ++band)
    {
        const float cx = rightArea.getX() + static_cast<float>(band) * (colW + colGap);
        const juce::Rectangle<float> card(cx, colTop, colW, colH);
        g.setColour(juce::Colour(0xff080a0e));
        g.fillRoundedRectangle(card, 5.0f);
        g.setColour(kCardBorder.withAlpha(0.75f));
        g.drawRoundedRectangle(card, 5.0f, 1.0f);

        // Band accent bar
        g.setColour(bandCols[band]);
        g.fillRoundedRectangle(card.getX() + 8.0f, card.getY(), card.getWidth() - 16.0f, 2.0f, 1.0f);

        const float widthPct = nbundle::dsp::loadFloat(processor.getState(), widthIds[band], 100.0f);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(bandCols[band]);
        g.drawText(bandNames[band], static_cast<int>(card.getX() + 8), static_cast<int>(card.getY() + 6), 80, 13, juce::Justification::centredLeft);

        g.setColour(kTextMain);
        g.drawText("W: " + nbundle::fmtPct(widthPct), static_cast<int>(card.getRight() - 68), static_cast<int>(card.getY() + 6), 60, 13, juce::Justification::centredRight);

        // Width history sparkline plot
        const juce::Rectangle<float> histRect(card.getX() + 8.0f, card.getY() + 21.0f, card.getWidth() - 16.0f, card.getHeight() - 62.0f);
        g.setColour(juce::Colour(0xff0e1218));
        g.fillRoundedRectangle(histRect, 3.0f);

        juce::Path trace;
        juce::Path fill;
        const int nPts = NImage::MeterSnapshot::kHistorySize;
        for (int i = 0; i < nPts; ++i)
        {
            const float normX = static_cast<float>(i) / static_cast<float>(nPts - 1);
            const float val = std::clamp(latestMeters.bandWidthHistory[static_cast<size_t>(band)][static_cast<size_t>(i)] * 1.4f, 0.0f, 1.0f);
            const float px = histRect.getX() + normX * histRect.getWidth();
            const float py = histRect.getBottom() - val * (histRect.getHeight() - 4.0f) - 2.0f;
            if (i == 0)
            {
                trace.startNewSubPath(px, py);
                fill.startNewSubPath(px, histRect.getBottom());
                fill.lineTo(px, py);
            }
            else
            {
                trace.lineTo(px, py);
                fill.lineTo(px, py);
            }
        }
        fill.lineTo(histRect.getRight(), histRect.getBottom());
        fill.closeSubPath();

        g.setColour(bandCols[band].withAlpha(0.18f));
        g.fillPath(fill);
        g.setColour(bandCols[band].withAlpha(0.92f));
        g.strokePath(trace, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Correlation Bar (-1 .. +1)
        const float corr = latestMeters.bandCorr[static_cast<size_t>(band)];
        const bool guardActive = (corrGuardIdx > 0) && (latestMeters.bandCorrGuardGr[static_cast<size_t>(band)] > 0.02f);
        const juce::Rectangle<float> corrLabelRect(card.getX() + 8.0f, card.getBottom() - 38.0f, card.getWidth() - 16.0f, 12.0f);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(guardActive ? kGold : kTextMuted);
        g.drawText(guardActive ? "GUARD ACTIVE" : "CORRELATION", corrLabelRect.toNearestInt(), juce::Justification::centredLeft);
        g.setColour(corr >= 0.0f ? kEmerald : kRedAlert);
        g.drawText((corr >= 0.0f ? "+" : "") + juce::String(corr, 2), corrLabelRect.toNearestInt(), juce::Justification::centredRight);

        const juce::Rectangle<float> corrBar(card.getX() + 8.0f, card.getBottom() - 24.0f, card.getWidth() - 16.0f, 9.0f);
        g.setColour(juce::Colour(0xff141922));
        g.fillRoundedRectangle(corrBar, 3.0f);

        const float midX = corrBar.getCentreX();
        const float fillW = std::abs(corr) * (corrBar.getWidth() * 0.5f);
        const float fillX = (corr >= 0.0f) ? midX : (midX - fillW);
        g.setColour(corr >= 0.0f ? bandCols[band] : kRedAlert);
        g.fillRoundedRectangle(fillX, corrBar.getY() + 1.5f, std::max(2.0f, fillW), corrBar.getHeight() - 3.0f, 2.0f);

        g.setColour(kTextDim);
        g.drawVerticalLine(static_cast<int>(midX), corrBar.getY(), corrBar.getBottom());

        if (corrGuardIdx > 0)
        {
            static constexpr float kCgThresholds[4] = { 0.0f, 0.0f, 0.2f, 0.4f };
            const float threshX = midX + kCgThresholds[corrGuardIdx] * (corrBar.getWidth() * 0.5f);
            g.setColour(kGold);
            g.fillRect(threshX - 0.75f, corrBar.getY() - 1.0f, 1.5f, corrBar.getHeight() + 2.0f);
        }

        // -1, 0, +1 ticks
        g.setFont(juce::Font(juce::FontOptions(7.5f)));
        g.drawText("-1", static_cast<int>(corrBar.getX()), static_cast<int>(corrBar.getBottom() + 1), 16, 10, juce::Justification::centredLeft);
        g.drawText("0", static_cast<int>(midX - 8), static_cast<int>(corrBar.getBottom() + 1), 16, 10, juce::Justification::centred);
        g.drawText("+1", static_cast<int>(corrBar.getRight() - 16), static_cast<int>(corrBar.getBottom() + 1), 16, 10, juce::Justification::centredRight);
    }
}

// ============================================================================
// NImageAudioProcessorEditor
// ============================================================================
NImageAudioProcessorEditor::NImageAudioProcessorEditor(NImageAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("solidOn", true);
    powerBtn.getProperties().set("accent", "eab354");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NImage::params::kPower, powerBtn);
    addAndMakeVisible(powerBtn);

    prevPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        const int idx = (processor.getCurrentProgram() - 1 + n) % n;
        processor.setCurrentProgram(idx);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        if (presetBrowser) presetBrowser->refresh();
    };
    addAndMakeVisible(prevPresetBtn);

    nextPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        const int idx = (processor.getCurrentProgram() + 1) % n;
        processor.setCurrentProgram(idx);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        if (presetBrowser) presetBrowser->refresh();
    };
    addAndMakeVisible(nextPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    static const char* kMonLabels[6]  = { "ST", "MONO", "SIDE", "L", "R", "SWAP" };
    static const char* kMonAccents[6] = { "eab354", "e05252", "c78cff", "4ea8e8", "4ea8e8", "f0a038" };
    for (int i = 0; i < 6; ++i)
    {
        auto& btn = monitorBtns[static_cast<size_t>(i)];
        btn.setButtonText(kMonLabels[i]);
        btn.getProperties().set("accent", kMonAccents[i]);
        btn.getProperties().set("solidOn", i != 0);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NImage::params::kMonitorMode, static_cast<float>(i));
            nbundle::dsp::setParamPlain(processor.getState(), NImage::params::kMonoCheck, 0.0f);
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<ImageOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: Crossover & Mono-Maker
    nbundle::configureRotary(xoverLowSlider,      "4ea8e8", false, 200.0);
    nbundle::configureRotary(xoverHighSlider,     "4ea8e8", false, 2800.0);
    nbundle::configureRotary(monoMakerFreqSlider, "eab354", false, 100.0);
    nbundle::configureRotary(stereoizeSlider,     "c78cff", false, 0.0);
    nbundle::configureRotary(dynWidthSlider,      "f0a038", false, 0.0);

    addAndMakeVisible(xoverLowSlider);
    addAndMakeVisible(xoverHighSlider);
    addAndMakeVisible(monoMakerFreqSlider);
    addAndMakeVisible(stereoizeSlider);
    addAndMakeVisible(dynWidthSlider);

    monoMakerBtn.getProperties().set("accent", "eab354");
    monoMakerAtt = std::make_unique<ButtonAttachment>(apvts, NImage::params::kMonoMaker, monoMakerBtn);
    addAndMakeVisible(monoMakerBtn);

    stereoizeModeBtn.getProperties().set("accent", "c78cff");
    stereoizeModeBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NImage::params::kStereoizeMode, 0);
        nbundle::dsp::setParamPlain(processor.getState(), NImage::params::kStereoizeMode, cur == 0 ? 1.0f : 0.0f);
        refreshControlStates();
    };
    addAndMakeVisible(stereoizeModeBtn);

    xoverLowAtt      = std::make_unique<SliderAttachment>(apvts, NImage::params::kXoverLow,      xoverLowSlider);
    xoverHighAtt     = std::make_unique<SliderAttachment>(apvts, NImage::params::kXoverHigh,     xoverHighSlider);
    monoMakerFreqAtt = std::make_unique<SliderAttachment>(apvts, NImage::params::kMonoMakerFreq, monoMakerFreqSlider);
    stereoizeAtt     = std::make_unique<SliderAttachment>(apvts, NImage::params::kStereoize,     stereoizeSlider);
    dynWidthAtt      = std::make_unique<SliderAttachment>(apvts, NImage::params::kDynWidth,      dynWidthSlider);

    // Card 2: 3-Band Width & Balance + Output
    nbundle::configureRotary(lowWidthSlider,  "e87b4a", false, 100.0);
    nbundle::configureRotary(lowPanSlider,    "e87b4a", true,  0.0);
    nbundle::configureRotary(midWidthSlider,  "4ea8e8", false, 100.0);
    nbundle::configureRotary(midPanSlider,    "4ea8e8", true,  0.0);
    nbundle::configureRotary(highWidthSlider, "42c288", false, 100.0);
    nbundle::configureRotary(highPanSlider,   "42c288", true,  0.0);
    nbundle::configureRotary(outputSlider,    "eab354", true,  0.0);

    addAndMakeVisible(lowWidthSlider);  addAndMakeVisible(lowPanSlider);  addAndMakeVisible(lowSoloBtn);
    addAndMakeVisible(midWidthSlider);  addAndMakeVisible(midPanSlider);  addAndMakeVisible(midSoloBtn);
    addAndMakeVisible(highWidthSlider); addAndMakeVisible(highPanSlider); addAndMakeVisible(highSoloBtn);
    addAndMakeVisible(outputSlider);

    autoGainBtn.getProperties().set("accent", "eab354");
    autoGainAtt = std::make_unique<ButtonAttachment>(apvts, NImage::params::kAutoGain, autoGainBtn);
    addAndMakeVisible(autoGainBtn);

    static const char* kCgLabels[4] = { "OFF", "0.0", "+0.2", "+0.4" };
    for (int i = 0; i < 4; ++i)
    {
        auto& btn = corrGuardBtns[static_cast<size_t>(i)];
        btn.setButtonText(kCgLabels[i]);
        btn.getProperties().set("accent", i == 0 ? "eab354" : "42c288");
        btn.getProperties().set("solidOn", i != 0);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NImage::params::kCorrGuard, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    lowSoloBtn.getProperties().set("accent", "e87b4a");
    midSoloBtn.getProperties().set("accent", "4ea8e8");
    highSoloBtn.getProperties().set("accent", "42c288");

    lowSoloAtt  = std::make_unique<ButtonAttachment>(apvts, NImage::params::kLowSolo,  lowSoloBtn);
    midSoloAtt  = std::make_unique<ButtonAttachment>(apvts, NImage::params::kMidSolo,  midSoloBtn);
    highSoloAtt = std::make_unique<ButtonAttachment>(apvts, NImage::params::kHighSolo, highSoloBtn);

    lowWidthAtt  = std::make_unique<SliderAttachment>(apvts, NImage::params::kLowWidth,  lowWidthSlider);
    lowPanAtt    = std::make_unique<SliderAttachment>(apvts, NImage::params::kLowPan,    lowPanSlider);
    midWidthAtt  = std::make_unique<SliderAttachment>(apvts, NImage::params::kMidWidth,  midWidthSlider);
    midPanAtt    = std::make_unique<SliderAttachment>(apvts, NImage::params::kMidPan,    midPanSlider);
    highWidthAtt = std::make_unique<SliderAttachment>(apvts, NImage::params::kHighWidth, highWidthSlider);
    highPanAtt   = std::make_unique<SliderAttachment>(apvts, NImage::params::kHighPan,   highPanSlider);
    outputAtt    = std::make_unique<SliderAttachment>(apvts, NImage::params::kOutput,    outputSlider);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nImage";
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> out;
        for (size_t i = 0; i < NImage::presets::kFactoryPresets.size(); ++i)
        {
            const auto& fp = NImage::presets::kFactoryPresets[i];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(static_cast<int>(i));
            e.name = fp.name;
            e.category = fp.category;
            e.factoryIndex = static_cast<int>(i);
            out.push_back(std::move(e));
        }
        auto dir = getUserPresetDir();
        if (dir.exists())
        {
            for (const auto& f : dir.findChildFiles(juce::File::findFiles, true, "*.xml"))
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                e.name = f.getFileNameWithoutExtension();
                e.category = "User";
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
    adapter.loadPreset = [this](const nbundle::PresetEntry& e, juce::String& status)
    {
        if (e.isUser)
        {
            if (processor.loadPresetFromFile(e.file))
            {
                currentUserPresetPath = e.file.getFullPathName();
                updatePresetDisplay();
                return true;
            }
            status = "Failed to load user preset";
            return false;
        }
        processor.setCurrentProgram(e.factoryIndex);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        return true;
    };
    adapter.onSaveAs = [this] { savePresetDialog(); };
    adapter.onInit = [this]
    {
        processor.initPreset();
        currentUserPresetPath.clear();
        updatePresetDisplay();
    };
    adapter.importPreset = [this](const juce::File& f, juce::String& status)
    {
        if (processor.loadPresetFromFile(f))
        {
            currentUserPresetPath = f.getFullPathName();
            updatePresetDisplay();
            return true;
        }
        status = "Invalid preset XML";
        return false;
    };
    adapter.onPresetChanged = [this] { updatePresetDisplay(); };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    setSize(kBaseW, kBaseH);
    const int savedScaleIdx = nbundle::nearestScaleIndex(nbundle::loadSavedUiScale("nImage", 1.0f), kScaleFactors);
    applyUiScale(savedScaleIdx, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NImageAudioProcessorEditor::~NImageAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NImageAudioProcessorEditor::getUserPresetDir()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Audio/Presets/nBundle Audio/nImage");
}

juce::String NImageAudioProcessorEditor::fmtBalance(double pct)
{
    const int v = static_cast<int>(std::lround(pct));
    if (v == 0)
        return "C";
    if (v < 0)
        return "L " + juce::String(-v) + "%";
    return "R " + juce::String(v) + "%";
}

void NImageAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    const float f = kScaleFactors[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    setScaleFactor(f);
    setSize(kBaseW, kBaseH);
    if (persist)
        nbundle::saveUiScale("nImage", f);
}

void NImageAudioProcessorEditor::savePresetDialog()
{
    auto dir = getUserPresetDir();
    dir.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser>("Save nImage Preset", dir, "*.xml");
    juce::Component::SafePointer<NImageAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f != juce::File{})
                                 {
                                     auto target = f.hasFileExtension(".xml") ? f : f.withFileExtension(".xml");
                                     if (safeThis->processor.savePresetToFile(target))
                                     {
                                         safeThis->currentUserPresetPath = target.getFullPathName();
                                         safeThis->updatePresetDisplay();
                                         if (safeThis->presetBrowser) safeThis->presetBrowser->refresh();
                                     }
                                 }
                             });
}

void NImageAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             nbundle::theme::kGold);
}

void NImageAudioProcessorEditor::refreshControlStates()
{
    const bool bActive = processor.isSlotBActive();
    slotABtn.setToggleState(!bActive, juce::dontSendNotification);
    slotBBtn.setToggleState(bActive, juce::dontSendNotification);
    slotABtn.getProperties().set("accent", "eab354");
    slotBBtn.getProperties().set("accent", "eab354");
    slotABtn.getProperties().set("solidOn", true);
    slotBBtn.getProperties().set("solidOn", true);

    const bool mmOn = monoMakerBtn.getToggleState();
    monoMakerFreqSlider.setEnabled(mmOn);

    auto& st = processor.getState();
    const bool monoCheckOn = nbundle::dsp::loadBool(st, NImage::params::kMonoCheck, false);
    const int monModeRaw = std::clamp(nbundle::dsp::loadInt(st, NImage::params::kMonitorMode, 0), 0, 5);
    const int effectiveMonMode = (monModeRaw == 0 && monoCheckOn) ? 1 : monModeRaw;
    for (int i = 0; i < 6; ++i)
        monitorBtns[static_cast<size_t>(i)].setToggleState(i == effectiveMonMode, juce::dontSendNotification);

    const int stMode = std::clamp(nbundle::dsp::loadInt(st, NImage::params::kStereoizeMode, 0), 0, 1);
    stereoizeModeBtn.setButtonText(stMode == 0 ? "CLASSIC" : "CLEAN AP");
    stereoizeModeBtn.setToggleState(stMode == 1, juce::dontSendNotification);

    const int cgIdx = std::clamp(nbundle::dsp::loadInt(st, NImage::params::kCorrGuard, 0), 0, 3);
    for (int i = 0; i < 4; ++i)
        corrGuardBtns[static_cast<size_t>(i)].setToggleState(i == cgIdx, juce::dontSendNotification);

    repaint();
}

void NImageAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);

    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          0.0f, false);

    refreshControlStates();
}

void NImageAudioProcessorEditor::resized()
{
    // Header (y=0..48)
    powerBtn.setBounds(142, 11, 28, 26);
    prevPresetBtn.setBounds(176, 11, 24, 26);
    presetDisplay.setBounds(202, 10, 230, 28);
    nextPresetBtn.setBounds(434, 11, 24, 26);
    savePresetBtn.setBounds(464, 11, 44, 26);

    slotABtn.setBounds(518, 11, 24, 26);
    copyABBtn.setBounds(544, 11, 20, 26);
    slotBBtn.setBounds(566, 11, 24, 26);
    undoBtn.setBounds(598, 11, 44, 26);
    redoBtn.setBounds(644, 11, 44, 26);

    // Monitor Audition Strip: ST | MONO | SIDE | L | R | SWAP
    const int monX[6] = { 698, 734, 778, 818, 844, 870 };
    const int monW[6] = {  34,  42,  38,  24,  24,  40 };
    for (int i = 0; i < 6; ++i)
        monitorBtns[static_cast<size_t>(i)].setBounds(monX[i], 11, monW[i], 26);

    scaleBtn.setBounds(918, 11, 50, 26);

    // Upper Deck (y=56..266)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 876, 210);
    meterBridge.setBounds(896, 56, 72, 210);

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size = 48)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    // Card 1: Crossover & Mono-Maker (x=12..328, y=276..548)
    placeKnob(xoverLowSlider,      92,  326, 48);
    placeKnob(xoverHighSlider,     248, 326, 48);
    monoMakerBtn.setBounds(24, 412, 88, 20);
    placeKnob(monoMakerFreqSlider, 68,  456, 44);
    stereoizeModeBtn.setBounds(126, 412, 88, 20);
    placeKnob(stereoizeSlider,     170, 448, 48);
    placeKnob(dynWidthSlider,      272, 448, 48);

    // Card 2: 3-Band Width & Balance (x=338..968, y=276..548)
    lowSoloBtn.setBounds(440, 310, 44, 20);
    placeKnob(lowWidthSlider,  421, 354, 46);
    placeKnob(lowPanSlider,    421, 454, 46);

    midSoloBtn.setBounds(590, 310, 44, 20);
    placeKnob(midWidthSlider,  571, 354, 46);
    placeKnob(midPanSlider,    571, 454, 46);

    highSoloBtn.setBounds(740, 310, 44, 20);
    placeKnob(highWidthSlider, 721, 354, 46);
    placeKnob(highPanSlider,   721, 454, 46);

    // MASTER sub-panel (x=804..956, y=304..534)
    autoGainBtn.setBounds(814, 333, 132, 22);
    placeKnob(outputSlider,    880, 376, 52);
    corrGuardBtns[0].setBounds(814, 468, 64, 22);
    corrGuardBtns[1].setBounds(882, 468, 64, 22);
    corrGuardBtns[2].setBounds(814, 494, 64, 22);
    corrGuardBtns[3].setBounds(882, 494, 64, 22);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NImageAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));
    drawBrandBadge(g, { 12, 4, 124, 40 }, "nImage", "MULTIBAND IMAGER");

    // Cards
    nbundle::drawCard(g, { 12,  276, 316, 272 }, "CROSSOVER & MONO-MAKER", kSky);
    nbundle::drawCard(g, { 338, 276, 630, 272 }, "3-BAND WIDTH & BALANCE", kGold);

    // Card 1 Knob Readouts
    nbundle::drawKnobReadout(g, xoverLowSlider,      "XOVER LOW",  nbundle::fmtFreq(xoverLowSlider.getValue()));
    nbundle::drawKnobReadout(g, xoverHighSlider,     "XOVER HIGH", nbundle::fmtFreq(xoverHighSlider.getValue()));
    nbundle::drawKnobReadout(g, monoMakerFreqSlider, "MM FREQ",    nbundle::fmtFreq(monoMakerFreqSlider.getValue()));
    nbundle::drawKnobReadout(g, stereoizeSlider,     "STEREOIZE",  nbundle::fmtPct(stereoizeSlider.getValue()));
    nbundle::drawKnobReadout(g, dynWidthSlider,      "DYN WIDTH",  nbundle::fmtPct(dynWidthSlider.getValue()));

    // Card 2 Sub-panels for Low / Mid / High / Output
    const int subX[4] = { 350, 500, 650, 804 };
    const int subW[4] = { 142, 142, 142, 152 };
    const char* subNames[4] = { "LOW", "MID", "HIGH", "MASTER" };
    const juce::Colour subCols[4] = { kCoral, kSky, kEmerald, kGold };

    for (int i = 0; i < 4; ++i)
    {
        const juce::Rectangle<int> sub(subX[i], 304, subW[i], 230);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(sub.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(sub.toFloat(), 5.0f, 1.0f);

        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(subCols[i]);
        g.drawText(subNames[i], sub.getX() + 10, sub.getY() + 7, 64, 16, juce::Justification::centredLeft);
    }

    nbundle::drawKnobReadout(g, lowWidthSlider,  "WIDTH",   nbundle::fmtPct(lowWidthSlider.getValue()));
    nbundle::drawKnobReadout(g, lowPanSlider,    "BALANCE", fmtBalance(lowPanSlider.getValue()));
    nbundle::drawKnobReadout(g, midWidthSlider,  "WIDTH",   nbundle::fmtPct(midWidthSlider.getValue()));
    nbundle::drawKnobReadout(g, midPanSlider,    "BALANCE", fmtBalance(midPanSlider.getValue()));
    nbundle::drawKnobReadout(g, highWidthSlider, "WIDTH",   nbundle::fmtPct(highWidthSlider.getValue()));
    nbundle::drawKnobReadout(g, highPanSlider,   "BALANCE", fmtBalance(highPanSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider,    "OUTPUT",  nbundle::fmtDb(outputSlider.getValue()));

    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("CORR GUARD", 814, 452, 132, 13, juce::Justification::centred);
}

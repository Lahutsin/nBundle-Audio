#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseW = 1120;
constexpr int kBaseH = 620;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

juce::String fmtHzShort(double hz)
{
    if (hz >= 1000.0)
        return juce::String(hz * 0.001, hz >= 10000.0 ? 1 : 2) + "k";
    return juce::String(static_cast<int>(std::round(hz))) + "Hz";
}

juce::String fmtRate(double hz)
{
    return juce::String(hz, hz < 10.0 ? 2 : 1) + " Hz";
}

juce::String fmtBits(double bits)
{
    return juce::String(bits, 1) + " bit";
}

juce::String fmtSec(double s)
{
    return juce::String(s, 2) + " s";
}

juce::String fmtSignedPct(double v)
{
    const int iv = static_cast<int>(std::round(v));
    return (iv > 0 ? "+" : "") + juce::String(iv) + "%";
}
} // namespace

//==============================================================================
// TapeOledDisplay — Animated Twin Magnetic Reels + Telemetry + Draggable Tone EQ
//==============================================================================
TapeOledDisplay::TapeOledDisplay(NTapeAudioProcessor& proc)
    : processor(proc)
{
    setTooltip("Animated magnetic tape transport & interactive Tone EQ (drag HPF/LPF nodes, double-click to reset)");
}

void TapeOledDisplay::updateData(const NTape::TapeTelemetry& tel, const NTape::ScopeSnapshot& sc, float dtSec)
{
    telemetry = tel;
    scope = sc;

    const float targetSpeed = tel.powered ? (1.65f * (1.0f + tel.wobbleExcursion * 0.55f)) : 0.0f;
    reelSpeedSmoothed += std::clamp(dtSec * 7.0f, 0.01f, 0.5f) * (targetSpeed - reelSpeedSmoothed);

    reelAngleL += reelSpeedSmoothed * dtSec;
    reelAngleR += reelSpeedSmoothed * 1.08f * dtSec;
    if (reelAngleL > juce::MathConstants<float>::twoPi) reelAngleL -= juce::MathConstants<float>::twoPi;
    if (reelAngleR > juce::MathConstants<float>::twoPi) reelAngleR -= juce::MathConstants<float>::twoPi;

    repaint();
}

juce::Rectangle<float> TapeOledDisplay::getPlotRect() const noexcept
{
    const auto b = getLocalBounds().toFloat();
    return { 318.0f, 34.0f, std::max(100.0f, b.getWidth() - 332.0f), std::max(60.0f, b.getHeight() - 52.0f) };
}

float TapeOledDisplay::freqToX(float hz, const juce::Rectangle<float>& plot) const noexcept
{
    const float f = std::clamp(hz, 20.0f, 20000.0f);
    const float norm = std::log10(f / 20.0f) / 3.0f;
    return plot.getX() + norm * plot.getWidth();
}

float TapeOledDisplay::xToFreq(float x, const juce::Rectangle<float>& plot) const noexcept
{
    const float norm = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return 20.0f * std::pow(10.0f, norm * 3.0f);
}

float TapeOledDisplay::dbToY(float db, const juce::Rectangle<float>& plot) const noexcept
{
    // Range: +8 dB (top) to -28 dB (bottom)
    const float clamped = std::clamp(db, -28.0f, 8.0f);
    const float norm = (8.0f - clamped) / 36.0f;
    return plot.getY() + norm * plot.getHeight();
}

juce::Point<float> TapeOledDisplay::getHpfHandlePos(const juce::Rectangle<float>& plot) const noexcept
{
    auto& st = processor.getState();
    const float hpf = nbundle::dsp::loadFloat(st, NTape::params::kToneHpf, 35.0f);
    const float yDb = static_cast<float>(processor.getEngine().computeToneResponseDb(hpf));
    return { freqToX(hpf, plot), dbToY(yDb, plot) };
}

juce::Point<float> TapeOledDisplay::getLpfHandlePos(const juce::Rectangle<float>& plot) const noexcept
{
    auto& st = processor.getState();
    const float lpf = nbundle::dsp::loadFloat(st, NTape::params::kToneLpf, 14500.0f);
    const float yDb = static_cast<float>(processor.getEngine().computeToneResponseDb(lpf));
    return { freqToX(lpf, plot), dbToY(yDb, plot) };
}

void TapeOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const auto plot = getPlotRect();
    const auto hpfPt = getHpfHandlePos(plot);
    const auto lpfPt = getLpfHandlePos(plot);
    const float dH = e.position.getDistanceFrom(hpfPt);
    const float dL = e.position.getDistanceFrom(lpfPt);

    DragTarget newHover = DragTarget::None;
    if (dH <= 14.0f && dH <= dL)
        newHover = DragTarget::Hpf;
    else if (dL <= 14.0f)
        newHover = DragTarget::Lpf;

    if (newHover != hoverTarget)
    {
        hoverTarget = newHover;
        setMouseCursor(hoverTarget != DragTarget::None
                           ? juce::MouseCursor::LeftRightResizeCursor
                           : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void TapeOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (dragTarget == DragTarget::None && hoverTarget != DragTarget::None)
    {
        hoverTarget = DragTarget::None;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void TapeOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto plot = getPlotRect();
    if (!plot.expanded(10.0f).contains(e.position))
        return;

    const auto hpfPt = getHpfHandlePos(plot);
    const auto lpfPt = getLpfHandlePos(plot);
    const float dH = e.position.getDistanceFrom(hpfPt);
    const float dL = e.position.getDistanceFrom(lpfPt);

    if (dH <= 18.0f && dH <= dL)
        dragTarget = DragTarget::Hpf;
    else if (dL <= 18.0f)
        dragTarget = DragTarget::Lpf;
    else
        dragTarget = (e.position.x < plot.getCentreX()) ? DragTarget::Hpf : DragTarget::Lpf;

    auto& st = processor.getState();
    const char* id = (dragTarget == DragTarget::Hpf) ? NTape::params::kToneHpf : NTape::params::kToneLpf;
    if (auto* p = st.getParameter(id))
    {
        p->beginChangeGesture();
        const float hz = xToFreq(e.position.x, plot);
        const float clamped = (dragTarget == DragTarget::Hpf)
            ? std::clamp(hz, 20.0f, 2000.0f)
            : std::clamp(hz, 1000.0f, 20000.0f);
        p->setValueNotifyingHost(p->convertTo0to1(clamped));
    }
    repaint();
}

void TapeOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (dragTarget == DragTarget::None)
        return;

    const auto plot = getPlotRect();
    auto& st = processor.getState();
    const char* id = (dragTarget == DragTarget::Hpf) ? NTape::params::kToneHpf : NTape::params::kToneLpf;
    if (auto* p = st.getParameter(id))
    {
        const float hz = xToFreq(e.position.x, plot);
        const float clamped = (dragTarget == DragTarget::Hpf)
            ? std::clamp(hz, 20.0f, 2000.0f)
            : std::clamp(hz, 1000.0f, 20000.0f);
        p->setValueNotifyingHost(p->convertTo0to1(clamped));
    }
    repaint();
}

void TapeOledDisplay::mouseUp(const juce::MouseEvent&)
{
    if (dragTarget == DragTarget::None)
        return;

    auto& st = processor.getState();
    const char* id = (dragTarget == DragTarget::Hpf) ? NTape::params::kToneHpf : NTape::params::kToneLpf;
    if (auto* p = st.getParameter(id))
        p->endChangeGesture();

    dragTarget = DragTarget::None;
    repaint();
}

void TapeOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto plot = getPlotRect();
    if (!plot.expanded(10.0f).contains(e.position))
        return;

    const float dH = e.position.getDistanceFrom(getHpfHandlePos(plot));
    const float dL = e.position.getDistanceFrom(getLpfHandlePos(plot));
    auto& st = processor.getState();
    if (dH <= dL)
        nbundle::dsp::setParamPlain(st, NTape::params::kToneHpf, 20.0f);
    else
        nbundle::dsp::setParamPlain(st, NTape::params::kToneLpf, 20000.0f);
    repaint();
}

void TapeOledDisplay::drawTapeReel(juce::Graphics& g, juce::Point<float> centre, float radius,
                                   float angleRad, float tapeFillFrac, bool active) const
{
    using namespace nbundle::theme;

    // Grounded shadow
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(centre.x - radius, centre.y - radius + 2.5f, radius * 2.0f, radius * 2.0f);

    // Magnetic oxide tape pack behind flange windows
    const float tapeR = radius * (0.44f + 0.44f * std::clamp(tapeFillFrac, 0.1f, 1.0f));
    g.setColour(juce::Colour(0xff2c1a12));
    g.fillEllipse(centre.x - tapeR, centre.y - tapeR, tapeR * 2.0f, tapeR * 2.0f);
    g.setColour(juce::Colour(0xff4a2b1c).withAlpha(0.65f));
    g.drawEllipse(centre.x - tapeR, centre.y - tapeR, tapeR * 2.0f, tapeR * 2.0f, 1.2f);

    // Outer anodized metallic reel flange
    juce::ColourGradient flangeGrad(juce::Colour(0xff2b3240), centre.x, centre.y - radius,
                                    juce::Colour(0xff141820), centre.x, centre.y + radius, false);
    g.setGradientFill(flangeGrad);
    g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);

    // Subtle concentric brushed grooves
    g.setColour(juce::Colours::white.withAlpha(0.045f));
    g.drawEllipse(centre.x - radius * 0.90f, centre.y - radius * 0.90f, radius * 1.80f, radius * 1.80f, 0.8f);
    g.setColour(active ? kGold.withAlpha(0.55f) : kBorderLight.withAlpha(0.5f));
    g.drawEllipse(centre.x - radius + 0.6f, centre.y - radius + 0.6f, (radius - 0.6f) * 2.0f, (radius - 0.6f) * 2.0f, 1.3f);

    // 3 classic NAB cutout windows revealing the dark magnetic tape pack underneath
    for (int i = 0; i < 3; ++i)
    {
        const float a = angleRad + static_cast<float>(i) * (juce::MathConstants<float>::twoPi / 3.0f);
        const float a0 = a - 0.36f;
        const float a1 = a + 0.36f;
        const float rIn = radius * 0.37f;
        const float rOut = radius * 0.82f;

        juce::Path win;
        win.addCentredArc(centre.x, centre.y, rOut, rOut, 0.0f, a0, a1, true);
        win.addCentredArc(centre.x, centre.y, rIn, rIn, 0.0f, a1, a0, false);
        win.closeSubPath();

        // Fill cutout with tape pack dark brown + subtle oxide ring
        g.setColour(juce::Colour(0xff24150e));
        g.fillPath(win);
        g.setColour(juce::Colour(0xff643b24).withAlpha(0.32f));
        g.strokePath(win, juce::PathStrokeType(0.9f));
    }

    // Center Champagne Gold NAB hub clamp
    const float hubR = radius * 0.27f;
    juce::ColourGradient hubGrad(active ? kGoldBright : kBorderLight, centre.x, centre.y - hubR,
                                 active ? kGold.darker(0.38f) : kCtrlBg, centre.x, centre.y + hubR, false);
    g.setGradientFill(hubGrad);
    g.fillEllipse(centre.x - hubR, centre.y - hubR, hubR * 2.0f, hubR * 2.0f);

    // 3 hub lock pins rotating with the reel
    for (int i = 0; i < 3; ++i)
    {
        const float a = angleRad + static_cast<float>(i) * (juce::MathConstants<float>::twoPi / 3.0f);
        const float px = centre.x + std::cos(a) * (hubR * 0.62f);
        const float py = centre.y + std::sin(a) * (hubR * 0.62f);
        g.setColour(kBgObsidian);
        g.fillEllipse(px - 2.0f, py - 2.0f, 4.0f, 4.0f);
    }

    // Center spindle screw
    g.setColour(kBgObsidian);
    g.fillEllipse(centre.x - 4.5f, centre.y - 4.5f, 9.0f, 9.0f);
    g.setColour(kGold.withAlpha(active ? 0.8f : 0.35f));
    g.drawEllipse(centre.x - 4.5f, centre.y - 4.5f, 9.0f, 9.0f, 1.0f);
}

void TapeOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();
    drawOledFrame(g, b, kGold, 7.0f);

    auto& st = processor.getState();
    const bool  powered   = nbundle::dsp::loadBool(st, NTape::params::kPower, true);
    const float magPct    = nbundle::dsp::loadFloat(st, NTape::params::kMagnitude, 100.0f);
    const int   satIdx    = std::clamp(nbundle::dsp::loadInt(st, NTape::params::kSatModel, 0), 0, NTape::params::kSatModelCount - 1);
    const float hpfHz     = nbundle::dsp::loadFloat(st, NTape::params::kToneHpf, 35.0f);
    const float lpfHz     = nbundle::dsp::loadFloat(st, NTape::params::kToneLpf, 14500.0f);
    const bool  wobbleOn  = nbundle::dsp::loadBool(st, NTape::params::kWobbleOn, true);
    const bool  noiseOn   = nbundle::dsp::loadBool(st, NTape::params::kNoiseOn, true);
    const bool  magOn     = nbundle::dsp::loadBool(st, NTape::params::kMagOn, true);

    // -------------------------------------------------------------------------
    // Top OLED Telemetry Header Bar (y = 5..26)
    // -------------------------------------------------------------------------
    {
        g.setFont(makeUiFont(9.5f, true));
        g.setColour(powered ? kGold : kTextDim);
        const juce::String deckTitle = powered
            ? (juce::String("TAPE TRANSPORT  |  ") + NTape::params::kSatModelNames[static_cast<size_t>(satIdx)])
            : "TAPE TRANSPORT  |  BYPASSED (PDC ALIGNED)";
        g.drawText(deckTitle, 14, 6, 300, 16, juce::Justification::centredLeft);

        g.setFont(makeMonoFont(9.5f, false));
        const juce::String wowStr = wobbleOn
            ? ((telemetry.wowCents >= 0.0f ? "+" : "") + juce::String(telemetry.wowCents, 1) + " c")
            : "OFF";
        const juce::String telStr = "MAG " + juce::String(static_cast<int>(std::round(magPct))) + "%"
                                  + "   |   PITCH " + wowStr
                                  + "   |   TONE " + fmtHzShort(hpfHz) + " - " + fmtHzShort(lpfHz)
                                  + "   |   PDC " + juce::String(telemetry.latencySamples) + " smp";
        g.setColour(kTextMain.withAlpha(0.85f));
        g.drawText(telStr, 318, 6, getWidth() - 332, 16, juce::Justification::centredRight);

        g.setColour(kCardBorder.withAlpha(0.70f));
        g.drawHorizontalLine(26, 10.0f, b.getWidth() - 10.0f);
    }

    // -------------------------------------------------------------------------
    // Left Section: Twin Rotating Magnetic Tape Reels & Head Block (x = 10..308)
    // -------------------------------------------------------------------------
    {
        const juce::Rectangle<float> deckArea(12.0f, 34.0f, 296.0f, b.getHeight() - 46.0f);
        g.setColour(kBgObsidian.withAlpha(0.85f));
        g.fillRoundedRectangle(deckArea, 6.0f);
        g.setColour(kCardBorder.withAlpha(0.85f));
        g.drawRoundedRectangle(deckArea, 6.0f, 1.0f);

        const juce::Point<float> leftReelC(deckArea.getX() + 74.0f, deckArea.getY() + 62.0f);
        const juce::Point<float> rightReelC(deckArea.getRight() - 74.0f, deckArea.getY() + 62.0f);
        const float reelR = 48.0f;

        // Magnetic tape ribbon path threading from left reel -> rollers -> head block -> right reel
        const float rollerY = deckArea.getBottom() - 28.0f;
        const juce::Point<float> rollerL(deckArea.getX() + 48.0f, rollerY);
        const juce::Point<float> rollerR(deckArea.getRight() - 48.0f, rollerY);
        const float headCenterX = deckArea.getCentreX();

        // Slight vertical tape flutter jitter driven by live wobbleExcursion
        const float tapeJit = powered ? (telemetry.wobbleExcursion * 1.4f) : 0.0f;
        juce::Path tapePath;
        tapePath.startNewSubPath(leftReelC.x - reelR * 0.65f, leftReelC.y + reelR * 0.55f);
        tapePath.lineTo(rollerL.x - 5.0f, rollerL.y + 4.0f);
        tapePath.lineTo(headCenterX - 28.0f, rollerY + 8.0f + tapeJit);
        tapePath.lineTo(headCenterX + 28.0f, rollerY + 8.0f - tapeJit);
        tapePath.lineTo(rollerR.x + 5.0f, rollerR.y + 4.0f);
        tapePath.lineTo(rightReelC.x + reelR * 0.65f, rightReelC.y + reelR * 0.55f);

        g.setColour(juce::Colour(0xff6b4128).withAlpha(powered ? 0.90f : 0.45f));
        g.strokePath(tapePath, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Draw twin reels
        drawTapeReel(g, leftReelC,  reelR, reelAngleL, 0.72f, powered);
        drawTapeReel(g, rightReelC, reelR, reelAngleR, 0.52f, powered);

        // Guide rollers
        for (const auto& rp : { rollerL, rollerR })
        {
            g.setColour(kBorderLight);
            g.fillEllipse(rp.x - 6.0f, rp.y - 6.0f, 12.0f, 12.0f);
            g.setColour(kBgObsidian);
            g.fillEllipse(rp.x - 2.5f, rp.y - 2.5f, 5.0f, 5.0f);
        }

        // Central Magnetic Head Block
        const juce::Rectangle<float> headRect(headCenterX - 32.0f, rollerY - 9.0f, 64.0f, 20.0f);
        g.setGradientFill(juce::ColourGradient(kCardTop, headRect.getX(), headRect.getY(),
                                               kCtrlBg, headRect.getX(), headRect.getBottom(), false));
        g.fillRoundedRectangle(headRect, 4.0f);
        g.setColour(powered ? kGold.withAlpha(0.55f) : kCardBorder);
        g.drawRoundedRectangle(headRect, 4.0f, 1.0f);
        g.setFont(makeMonoFont(7.8f, true));
        g.setColour(powered ? kGold : kTextDim);
        g.drawText("REPRO HEAD", headRect.toNearestInt(), juce::Justification::centred);

        // Live Retro Activity LEDs (CRACKLE, DROP L/R, ENV)
        auto drawLedPill = [&](float x, float y, float w, const juce::String& lbl, float intensity, juce::Colour col)
        {
            const juce::Rectangle<float> pr(x, y, w, 14.0f);
            const float a = std::clamp(intensity, 0.0f, 1.0f);
            g.setColour(a > 0.08f ? col.withAlpha(0.14f + 0.32f * a) : kSurfaceWell);
            g.fillRoundedRectangle(pr, 3.0f);
            g.setColour(a > 0.08f ? col.withAlpha(0.55f + 0.45f * a) : kCardBorder);
            g.drawRoundedRectangle(pr, 3.0f, 0.8f);
            g.setFont(makeUiFont(7.5f, true));
            g.setColour(a > 0.12f ? col.brighter(0.25f) : kTextDim);
            g.drawText(lbl, pr.toNearestInt(), juce::Justification::centred);
        };

        const float ledY = deckArea.getBottom() - 18.0f;
        drawLedPill(deckArea.getX() + 10.0f,  ledY, 56.0f, "CRACKLE", noiseOn ? telemetry.crackleFlash : 0.0f, kGold);
        drawLedPill(deckArea.getRight() - 66.0f, ledY, 56.0f, "DROPOUT",
                    magOn ? std::max(telemetry.dropoutDepthL, telemetry.dropoutDepthR) * 1.4f : 0.0f, kCoral);
    }

    // -------------------------------------------------------------------------
    // Right Section: Waveform + Wobble Ribbon + Interactive Tone EQ Curve
    // -------------------------------------------------------------------------
    const auto plot = getPlotRect();
    g.setColour(kBgObsidian.withAlpha(0.88f));
    g.fillRoundedRectangle(plot, 6.0f);

    // Subtle dropout warning tint flash inside plot when magnetic dropout fires
    const float dropPeak = std::max(telemetry.dropoutDepthL, telemetry.dropoutDepthR);
    if (powered && magOn && dropPeak > 0.08f)
    {
        g.setColour(kCoral.withAlpha(std::min(0.14f, dropPeak * 0.16f)));
        g.fillRoundedRectangle(plot, 6.0f);
    }

    // Log frequency grid lines & labels
    constexpr std::array<float, 8> gridFreqs { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
    g.setFont(makeMonoFont(8.0f));
    for (float f : gridFreqs)
    {
        const float gx = freqToX(f, plot);
        g.setColour(kCardBorder.withAlpha(0.45f));
        g.drawVerticalLine(juce::roundToInt(gx), plot.getY() + 2.0f, plot.getBottom() - 2.0f);
        g.setColour(kTextDim);
        g.drawText(fmtHzShort(f), juce::roundToInt(gx) - 18, juce::roundToInt(plot.getBottom()) + 1,
                   36, 12, juce::Justification::centred);
    }

    // Horizontal dB grid lines (+6, 0, -6, -12, -24 dB)
    for (float db : { 6.0f, 0.0f, -6.0f, -12.0f, -24.0f })
    {
        const float gy = dbToY(db, plot);
        g.setColour(db == 0.0f ? kBorderLight.withAlpha(0.55f) : kCardBorder.withAlpha(0.35f));
        g.drawHorizontalLine(juce::roundToInt(gy), plot.getX() + 2.0f, plot.getRight() - 2.0f);
    }

    // Clip dynamic traces inside plot
    {
        juce::Graphics::ScopedSaveState clipState(g);
        g.reduceClipRegion(plot.toNearestInt().reduced(1));

        const float waveMidY = plot.getCentreY() + 6.0f;
        const float waveAmp  = plot.getHeight() * 0.36f;

        // 1) Live Waveform Trace (Champagne Gold)
        juce::Path wavePath;
        juce::Path wobblePath;
        for (int i = 0; i < NTape::kScopeSize; ++i)
        {
            const int idx  = (scope.writePos  + i) & (NTape::kScopeSize - 1);
            const int midx = (scope.wobblePos + i) & (NTape::kScopeSize - 1);
            const float px = plot.getX() + (static_cast<float>(i) / static_cast<float>(NTape::kScopeSize - 1)) * plot.getWidth();
            const float wy = waveMidY - std::clamp(scope.wave[static_cast<size_t>(idx)], -1.2f, 1.2f) * waveAmp;
            const float my = dbToY(-18.0f, plot) - std::clamp(scope.wobbleRibbon[static_cast<size_t>(midx)], -1.0f, 1.0f) * 26.0f;
            if (i == 0)
            {
                wavePath.startNewSubPath(px, wy);
                wobblePath.startNewSubPath(px, my);
            }
            else
            {
                wavePath.lineTo(px, wy);
                wobblePath.lineTo(px, my);
            }
        }

        // Draw subtle waveform glow
        drawGlowingPath(g, wavePath, kGold.withAlpha(powered ? 0.50f : 0.18f), 1.4f, 0.18f);

        // 2) Live Wow/Flutter Pitch Excursion Ribbon (Orchid Violet)
        if (powered && wobbleOn)
            drawGlowingPath(g, wobblePath, kModAccent.withAlpha(0.72f), 1.5f, 0.20f);

        // 3) Tone Frequency Response Curve (HPF + Head-Bump + LPF)
        juce::Path toneCurve;
        juce::Path toneFill;
        const int numPts = 140;
        for (int i = 0; i < numPts; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(numPts - 1);
            const float hz = 20.0f * std::pow(10.0f, norm * 3.0f);
            const float px = plot.getX() + norm * plot.getWidth();
            const float db = static_cast<float>(processor.getEngine().computeToneResponseDb(hz));
            const float py = dbToY(db, plot);
            if (i == 0)
            {
                toneCurve.startNewSubPath(px, py);
                toneFill.startNewSubPath(px, plot.getBottom());
                toneFill.lineTo(px, py);
            }
            else
            {
                toneCurve.lineTo(px, py);
                toneFill.lineTo(px, py);
            }
        }
        toneFill.lineTo(plot.getRight(), plot.getBottom());
        toneFill.closeSubPath();

        g.setGradientFill(juce::ColourGradient(kEmerald.withAlpha(powered ? 0.16f : 0.05f), plot.getX(), plot.getY(),
                                               juce::Colours::transparentBlack, plot.getX(), plot.getBottom(), false));
        g.fillPath(toneFill);
        drawGlowingPath(g, toneCurve, powered ? kEmerald : kTextDim, 2.0f, 0.24f);

        // 4) Interactive Draggable HPF & LPF Nodes
        auto drawHandle = [&](juce::Point<float> pt, juce::Colour col, const juce::String& tag, bool active)
        {
            const float r = active ? 6.5f : 5.2f;
            g.setColour(col.withAlpha(active ? 0.38f : 0.22f));
            g.fillEllipse(pt.x - r * 1.9f, pt.y - r * 1.9f, r * 3.8f, r * 3.8f);
            g.setColour(kBgObsidian);
            g.fillEllipse(pt.x - r, pt.y - r, r * 2.0f, r * 2.0f);
            g.setColour(active ? col.brighter(0.25f) : col);
            g.drawEllipse(pt.x - r, pt.y - r, r * 2.0f, r * 2.0f, 2.0f);

            const float tx = std::clamp(pt.x - 24.0f, plot.getX() + 4.0f, plot.getRight() - 52.0f);
            const float ty = std::max(plot.getY() + 4.0f, pt.y - 20.0f);
            g.setFont(makeMonoFont(8.5f, true));
            g.setColour(active ? kTextMain : col.brighter(0.15f));
            g.drawText(tag, juce::roundToInt(tx), juce::roundToInt(ty), 48, 12, juce::Justification::centred);
        };

        drawHandle(getHpfHandlePos(plot), kCoral, "HPF", dragTarget == DragTarget::Hpf || hoverTarget == DragTarget::Hpf);
        drawHandle(getLpfHandlePos(plot), kSky,   "LPF", dragTarget == DragTarget::Lpf || hoverTarget == DragTarget::Lpf);
    }

    // Plot outer border
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(plot, 6.0f, 1.0f);

    // Compact Legend in top-left corner of plot
    {
        g.setFont(makeUiFont(8.0f, true));
        g.setColour(kGold.withAlpha(0.85f));
        g.fillRoundedRectangle(plot.getX() + 8.0f, plot.getY() + 7.0f, 8.0f, 3.0f, 1.0f);
        g.drawText("WAVE", juce::roundToInt(plot.getX()) + 19, juce::roundToInt(plot.getY()) + 2, 34, 12, juce::Justification::centredLeft);

        g.setColour(kModAccent);
        g.fillRoundedRectangle(plot.getX() + 58.0f, plot.getY() + 7.0f, 8.0f, 3.0f, 1.0f);
        g.drawText("WOBBLE", juce::roundToInt(plot.getX()) + 69, juce::roundToInt(plot.getY()) + 2, 46, 12, juce::Justification::centredLeft);

        g.setColour(kEmerald);
        g.fillRoundedRectangle(plot.getX() + 120.0f, plot.getY() + 7.0f, 8.0f, 3.0f, 1.0f);
        g.drawText("TONE EQ (DRAG)", juce::roundToInt(plot.getX()) + 131, juce::roundToInt(plot.getY()) + 2, 92, 12, juce::Justification::centredLeft);
    }
}

//==============================================================================
// NTapeAudioProcessorEditor
//==============================================================================
NTapeAudioProcessorEditor::NTapeAudioProcessorEditor(NTapeAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);

    auto& apvts = processor.getState();

    // -------------------------------------------------------------------------
    // Header Controls
    // -------------------------------------------------------------------------
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    powerBtn.setTooltip("Master Bypass (exact PDC matched)");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NTape::params::kPower, powerBtn);
    addAndMakeVisible(powerBtn);

    prevPresetBtn.setTooltip("Previous factory preset");
    prevPresetBtn.onClick = [this]
    {
        const int cur = processor.getCurrentProgram();
        const int total = processor.getNumPrograms();
        processor.setCurrentProgram((cur - 1 + total) % total);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
    };
    addAndMakeVisible(prevPresetBtn);

    nextPresetBtn.setTooltip("Next factory preset");
    nextPresetBtn.onClick = [this]
    {
        const int cur = processor.getCurrentProgram();
        const int total = processor.getNumPrograms();
        processor.setCurrentProgram((cur + 1) % total);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
    };
    addAndMakeVisible(nextPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.setTooltip("Save current settings as a user preset");
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("accent", "eab354");
    slotABtn.setTooltip("Compare Slot A");
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    addAndMakeVisible(slotABtn);

    copyABBtn.setTooltip("Copy active A/B slot to inactive slot");
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); refreshControlStates(); };
    addAndMakeVisible(copyABBtn);

    slotBBtn.getProperties().set("accent", "4ea8e8");
    slotBBtn.setTooltip("Compare Slot B");
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    addAndMakeVisible(slotBBtn);

    undoBtn.setTooltip("Undo last parameter change");
    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);

    redoBtn.setTooltip("Redo last undone parameter change");
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(redoBtn);

    scaleBtn.setTooltip("Cycle UI scale (75% / 100% / 125% / 150%)");
    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // -------------------------------------------------------------------------
    // Upper Deck
    // -------------------------------------------------------------------------
    oledDisplay = std::make_unique<TapeOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // -------------------------------------------------------------------------
    // Helper Lambdas for Knobs, Toggles & Combos
    // -------------------------------------------------------------------------
    auto initKnob = [this](juce::Slider& s, const juce::String& accentHex, double defVal,
                           const juce::String& tip, bool bipolar = false, bool isHero = false)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        if (isHero)
            s.getProperties().set("hero", true);
        s.setTooltip(tip);
        s.onValueChange = [this] { repaint(); };
        addAndMakeVisible(s);
    };

    auto initModuleToggle = [this](juce::ToggleButton& b, const juce::String& accentHex, const juce::String& tip)
    {
        b.getProperties().set("accent", accentHex);
        b.getProperties().set("solidOn", true);
        b.setTooltip(tip);
        b.onStateChange = [this] { refreshControlStates(); };
        addAndMakeVisible(b);
    };

    // 1. NOISE & VINYL
    initModuleToggle(noiseOnBtn, "eab354", "Enable/disable Noise & Vinyl generator");
    noiseOnAtt = std::make_unique<ButtonAttachment>(apvts, NTape::params::kNoiseOn, noiseOnBtn);
    for (int i = 0; i < NTape::params::kNoiseTypeCount; ++i)
        noiseTypeBox.addItem(NTape::params::kNoiseTypeNames[static_cast<size_t>(i)], i + 1);
    noiseTypeBox.setTooltip("Select vintage noise texture model");
    addAndMakeVisible(noiseTypeBox);
    noiseTypeAtt = std::make_unique<ComboBoxAttachment>(apvts, NTape::params::kNoiseType, noiseTypeBox);

    initKnob(noiseLevelSlider,  "eab354", 30.0, "Noise & vinyl crackle output level");
    initKnob(noiseFollowSlider, "eab354", 65.0, "Envelope follower: ducks noise during silence and breathes with audio");
    initKnob(noiseToneSlider,   "eab354",  0.0, "Noise tilt EQ (dark warm to crisp bright)", true);
    noiseLevelAtt  = std::make_unique<SliderAttachment>(apvts, NTape::params::kNoiseLevel,  noiseLevelSlider);
    noiseFollowAtt = std::make_unique<SliderAttachment>(apvts, NTape::params::kNoiseFollow, noiseFollowSlider);
    noiseToneAtt   = std::make_unique<SliderAttachment>(apvts, NTape::params::kNoiseTone,   noiseToneSlider);

    // 2. WOBBLE
    initModuleToggle(wobbleOnBtn, "c78cff", "Enable/disable organic Wow & Flutter pitch modulation");
    wobbleOnAtt = std::make_unique<ButtonAttachment>(apvts, NTape::params::kWobbleOn, wobbleOnBtn);
    initKnob(wowDepthSlider,     "c78cff", 32.0, "Slow tape capstan Wow modulation depth");
    initKnob(wowRateSlider,      "c78cff",  0.65,"Slow Wow modulation rate (Hz)");
    initKnob(flutterDepthSlider, "c78cff", 20.0, "Fast tape guide Flutter modulation depth");
    initKnob(flutterRateSlider,  "c78cff",  9.5, "Fast Flutter modulation rate (Hz)");
    initKnob(wobbleStereoSlider, "c78cff", 35.0, "Stereo L/R phase spread for wide tape warble");
    wowDepthAtt     = std::make_unique<SliderAttachment>(apvts, NTape::params::kWowDepth,     wowDepthSlider);
    wowRateAtt      = std::make_unique<SliderAttachment>(apvts, NTape::params::kWowRate,      wowRateSlider);
    flutterDepthAtt = std::make_unique<SliderAttachment>(apvts, NTape::params::kFlutterDepth, flutterDepthSlider);
    flutterRateAtt  = std::make_unique<SliderAttachment>(apvts, NTape::params::kFlutterRate,  flutterRateSlider);
    wobbleStereoAtt = std::make_unique<SliderAttachment>(apvts, NTape::params::kWobbleStereo, wobbleStereoSlider);

    // 3. DISTORT
    initModuleToggle(satOnBtn, "e87b4a", "Enable/disable 2x oversampled ADAA magnetic tape saturation");
    satOnAtt = std::make_unique<ButtonAttachment>(apvts, NTape::params::kSatOn, satOnBtn);
    for (int i = 0; i < NTape::params::kSatModelCount; ++i)
        satModelBox.addItem(NTape::params::kSatModelNames[static_cast<size_t>(i)], i + 1);
    satModelBox.setTooltip("Select magnetic tape / tube / crunch saturation topology");
    addAndMakeVisible(satModelBox);
    satModelAtt = std::make_unique<ComboBoxAttachment>(apvts, NTape::params::kSatModel, satModelBox);

    initKnob(satDriveSlider, "e87b4a", 36.0, "Tape saturation drive intensity");
    initKnob(satBiasSlider,  "e87b4a", 12.0, "Asymmetric magnetic bias (adds warm even-order H2 harmonics)", true);
    initKnob(satFocusSlider, "e87b4a", 45.0, "Tape head-bump & pre-emphasis/HF self-erasure focus");
    satDriveAtt = std::make_unique<SliderAttachment>(apvts, NTape::params::kSatDrive, satDriveSlider);
    satBiasAtt  = std::make_unique<SliderAttachment>(apvts, NTape::params::kSatBias,  satBiasSlider);
    satFocusAtt = std::make_unique<SliderAttachment>(apvts, NTape::params::kSatFocus, satFocusSlider);

    // 4. DIGITAL
    initModuleToggle(digitalOnBtn, "42b8d4", "Enable/disable vintage SP-1200 / MPC bit & sample-rate crush");
    digitalOnAtt = std::make_unique<ButtonAttachment>(apvts, NTape::params::kDigitalOn, digitalOnBtn);
    initKnob(bitDepthSlider,    "42b8d4", 12.0,    "Bit-depth quantization (4 to 24 bit)");
    initKnob(srReduceSlider,    "42b8d4", 22000.0, "Sample-rate decimation frequency (1 to 48 kHz)");
    initKnob(crushSmoothSlider, "42b8d4", 25.0,    "Analog reconstruction post-smoothing filter");
    bitDepthAtt    = std::make_unique<SliderAttachment>(apvts, NTape::params::kBitDepth,    bitDepthSlider);
    srReduceAtt    = std::make_unique<SliderAttachment>(apvts, NTape::params::kSrReduce,    srReduceSlider);
    crushSmoothAtt = std::make_unique<SliderAttachment>(apvts, NTape::params::kCrushSmooth, crushSmoothSlider);

    // 5. MAGNETIC
    initModuleToggle(magOnBtn, "f0a038", "Enable/disable magnetic tape oxide wear & stochastic dropouts");
    magOnAtt = std::make_unique<ButtonAttachment>(apvts, NTape::params::kMagOn, magOnBtn);
    initKnob(wearSlider,       "f0a038", 24.0, "Continuous magnetic oxide HF wear & amplitude wander");
    initKnob(dropoutsSlider,   "f0a038", 18.0, "Stochastic smooth magnetic tape dropout frequency & depth");
    initKnob(stereoWearSlider, "f0a038", 45.0, "Independent L/R stereo azimuth wear & dropout unlink");
    wearAtt       = std::make_unique<SliderAttachment>(apvts, NTape::params::kWear,       wearSlider);
    dropoutsAtt   = std::make_unique<SliderAttachment>(apvts, NTape::params::kDropouts,   dropoutsSlider);
    stereoWearAtt = std::make_unique<SliderAttachment>(apvts, NTape::params::kStereoWear, stereoWearSlider);

    // 6. SPACE
    initModuleToggle(spaceOnBtn, "4ea8e8", "Enable/disable compact vintage 4-line Hadamard FDN spring/plate space");
    spaceOnAtt = std::make_unique<ButtonAttachment>(apvts, NTape::params::kSpaceOn, spaceOnBtn);
    initKnob(spaceDecaySlider, "4ea8e8", 0.75, "Vintage spring/plate reverb decay time (0.1 to 3.0 s)");
    initKnob(spaceMixSlider,   "4ea8e8", 18.0, "Space wet blend amount");
    spaceDecayAtt = std::make_unique<SliderAttachment>(apvts, NTape::params::kSpaceDecay, spaceDecaySlider);
    spaceMixAtt   = std::make_unique<SliderAttachment>(apvts, NTape::params::kSpaceMix,   spaceMixSlider);

    // MASTER CONSOLE STRIP
    initKnob(magnitudeSlider, "eab354", 100.0, "Master MAGNITUDE macro: scales all 6 retro modules & tone smoothly from 0% to 100%", false, true);
    initKnob(toneHpfSlider,   "e87b4a",  35.0, "Vintage band-limiting High-Pass Filter (20 to 2000 Hz)");
    initKnob(toneLpfSlider,   "4ea8e8", 14500.0,"Vintage band-limiting Low-Pass Filter (1 to 20 kHz)");
    initKnob(widthSlider,     "42c288", 100.0, "Mid/Side stereo width (0% mono to 200% wide)");
    initKnob(inputSlider,     "eab354",   0.0, "Input drive gain (-18 to +18 dB)", true);
    initKnob(mixSlider,       "eab354", 100.0, "Parallel Dry/Wet Mix (PDC aligned)");
    initKnob(outputSlider,    "eab354",   0.0, "Output trim gain (-18 to +18 dB)", true);

    magnitudeAtt = std::make_unique<SliderAttachment>(apvts, NTape::params::kMagnitude, magnitudeSlider);
    toneHpfAtt   = std::make_unique<SliderAttachment>(apvts, NTape::params::kToneHpf,   toneHpfSlider);
    toneLpfAtt   = std::make_unique<SliderAttachment>(apvts, NTape::params::kToneLpf,   toneLpfSlider);
    widthAtt     = std::make_unique<SliderAttachment>(apvts, NTape::params::kWidth,     widthSlider);
    inputAtt     = std::make_unique<SliderAttachment>(apvts, NTape::params::kInputDb,   inputSlider);
    mixAtt       = std::make_unique<SliderAttachment>(apvts, NTape::params::kMix,       mixSlider);
    outputAtt    = std::make_unique<SliderAttachment>(apvts, NTape::params::kOutputDb,  outputSlider);

    autoGainBtn.getProperties().set("accent", "42c288");
    autoGainBtn.setTooltip("Smooth RMS auto-gain compensation (freezes during silence)");
    autoGainAtt = std::make_unique<ButtonAttachment>(apvts, NTape::params::kAutoGain, autoGainBtn);
    addAndMakeVisible(autoGainBtn);

    // -------------------------------------------------------------------------
    // Overlay Preset Browser
    // -------------------------------------------------------------------------
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nTape";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& pr = NTape::presets::kFactoryPresets[static_cast<size_t>(i)];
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
        if (!file.existsAsFile())
            return false;
        const auto dest = getUserPresetDir().getChildFile(file.getFileName());
        if (file.copyFileTo(dest) && processor.loadPresetFromFile(dest))
        {
            currentUserPresetPath = dest.getFullPathName();
            statusOut = "Imported " + dest.getFileNameWithoutExtension();
            return true;
        }
        statusOut = "Import failed";
        return false;
    };
    adapter.deletePreset = [this](const nbundle::PresetEntry& e, juce::String& statusOut) -> bool
    {
        if (!e.isUser || !e.file.existsAsFile())
            return false;
        if (e.file.deleteFile())
        {
            if (currentUserPresetPath == e.file.getFullPathName())
                currentUserPresetPath.clear();
            statusOut = "Deleted " + e.name;
            return true;
        }
        statusOut = "Could not delete preset";
        return false;
    };
    adapter.renamePreset = [this](const nbundle::PresetEntry& e, const juce::String& newName, juce::String& statusOut) -> bool
    {
        if (!e.isUser || !e.file.existsAsFile() || newName.trim().isEmpty())
            return false;
        const auto dest = e.file.getSiblingFile(newName.trim() + ".xml");
        if (e.file.moveFileTo(dest))
        {
            if (currentUserPresetPath == e.file.getFullPathName())
                currentUserPresetPath = dest.getFullPathName();
            statusOut = "Renamed to " + newName.trim();
            return true;
        }
        statusOut = "Rename failed";
        return false;
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this]
    {
        updatePresetDisplay();
        refreshControlStates();
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    const float savedScale = nbundle::loadSavedUiScale("nTape", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseW, kBaseH);
    applyUiScale(scaleIndex, false);

    updatePresetDisplay();
    refreshControlStates();
    lastFrameTimeMs = juce::Time::getMillisecondCounterHiRes();
    startTimerHz(30);
}

NTapeAudioProcessorEditor::~NTapeAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NTapeAudioProcessorEditor::getUserPresetDir()
{
    auto dir = nbundle::getCanonicalUserPresetsDir("nTape");
    dir.createDirectory();
    return dir;
}

void NTapeAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    if (persist)
        nbundle::saveUiScale("nTape", s);
}

void NTapeAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nTape Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NTapeAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto target = fc.getResult();
                                 if (target == juce::File())
                                     return;
                                 if (!target.hasFileExtension(".xml"))
                                     target = target.withFileExtension(".xml");
                                 if (safeThis->processor.savePresetToFile(target))
                                 {
                                     safeThis->currentUserPresetPath = target.getFullPathName();
                                     safeThis->updatePresetDisplay();
                                     if (safeThis->presetBrowser)
                                         safeThis->presetBrowser->refresh();
                                 }
                             });
}

void NTapeAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NTapeAudioProcessorEditor::refreshControlStates()
{
    auto& st = processor.getState();
    const bool bActive = processor.isSlotBActive();
    slotABtn.setToggleState(!bActive, juce::dontSendNotification);
    slotBBtn.setToggleState(bActive, juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());

    const bool nOn = nbundle::dsp::loadBool(st, NTape::params::kNoiseOn, true);
    noiseTypeBox.setEnabled(nOn);
    noiseLevelSlider.setEnabled(nOn);
    noiseFollowSlider.setEnabled(nOn);
    noiseToneSlider.setEnabled(nOn);

    const bool wOn = nbundle::dsp::loadBool(st, NTape::params::kWobbleOn, true);
    wowDepthSlider.setEnabled(wOn);
    wowRateSlider.setEnabled(wOn);
    flutterDepthSlider.setEnabled(wOn);
    flutterRateSlider.setEnabled(wOn);
    wobbleStereoSlider.setEnabled(wOn);

    const bool sOn = nbundle::dsp::loadBool(st, NTape::params::kSatOn, true);
    satModelBox.setEnabled(sOn);
    satDriveSlider.setEnabled(sOn);
    satBiasSlider.setEnabled(sOn);
    satFocusSlider.setEnabled(sOn);

    const bool dOn = nbundle::dsp::loadBool(st, NTape::params::kDigitalOn, false);
    bitDepthSlider.setEnabled(dOn);
    srReduceSlider.setEnabled(dOn);
    crushSmoothSlider.setEnabled(dOn);

    const bool mOn = nbundle::dsp::loadBool(st, NTape::params::kMagOn, true);
    wearSlider.setEnabled(mOn);
    dropoutsSlider.setEnabled(mOn);
    stereoWearSlider.setEnabled(mOn);

    const bool spOn = nbundle::dsp::loadBool(st, NTape::params::kSpaceOn, true);
    spaceDecaySlider.setEnabled(spOn);
    spaceMixSlider.setEnabled(spOn);

    repaint();
}

void NTapeAudioProcessorEditor::timerCallback()
{
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const float dtSec = (lastFrameTimeMs > 0.0)
        ? static_cast<float>(std::clamp((nowMs - lastFrameTimeMs) * 0.001, 0.004, 0.15))
        : (1.0f / 30.0f);
    lastFrameTimeMs = nowMs;

    currentTelemetry = processor.getEngine().getTelemetry();
    const auto scope = processor.getEngine().getScopeSnapshot();

    if (oledDisplay)
        oledDisplay->updateData(currentTelemetry, scope, dtSec);

    meterBridge.setLevels(currentTelemetry.inDbL, currentTelemetry.inDbR,
                          currentTelemetry.outDbL, currentTelemetry.outDbR,
                          currentTelemetry.grActivityDb, true);

    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NTapeAudioProcessorEditor::resized()
{
    // -------------------------------------------------------------------------
    // Top Header Bar (y = 0..46)
    // -------------------------------------------------------------------------
    const int hy = 10;
    const int hh = 26;
    powerBtn.setBounds(218, hy, 28, hh);

    prevPresetBtn.setBounds(254, hy, 24, hh);
    presetDisplay.setBounds(282, hy, 266, hh);
    nextPresetBtn.setBounds(552, hy, 24, hh);
    savePresetBtn.setBounds(582, hy, 48, hh);

    slotABtn.setBounds(644, hy, 26, hh);
    copyABBtn.setBounds(672, hy, 22, hh);
    slotBBtn.setBounds(696, hy, 26, hh);

    undoBtn.setBounds(734, hy, 46, hh);
    redoBtn.setBounds(784, hy, 46, hh);

    osBadgeRect = { 966, hy, 64, hh };
    scaleBtn.setBounds(1040, hy, 68, hh);

    // -------------------------------------------------------------------------
    // Upper Deck + Right MeterBridge
    // -------------------------------------------------------------------------
    meterBridge.setBounds(1030, 54, 78, 554);
    if (oledDisplay)
        oledDisplay->setBounds(12, 54, 1010, 198);

    // -------------------------------------------------------------------------
    // Lower Deck: 6 Equal-Width Modular Strip Cards (y = 260..488, h = 228)
    // -------------------------------------------------------------------------
    const int cardY = 260;
    const int cardH = 228;
    const int gap = 8;
    const int baseW = (1010 - 5 * gap) / 6; // 161 px
    int curX = 12;
    for (int i = 0; i < 6; ++i)
    {
        const int w = (i < 4) ? (baseW + 1) : baseW; // total = 4*162 + 2*161 + 40 = 1010 exact!
        stripCards[static_cast<size_t>(i)] = { curX, cardY, w, cardH };
        curX += w + gap;
    }

    // 1. NOISE card layout
    {
        const auto c = stripCards[0];
        noiseOnBtn.setBounds(c.getRight() - 46, c.getY() + 6, 38, 18);
        noiseTypeBox.setBounds(c.getX() + 10, c.getY() + 33, c.getWidth() - 20, 22);
        noiseLevelSlider.setBounds(c.getCentreX() - 28, c.getY() + 74, 56, 56);
        noiseFollowSlider.setBounds(c.getX() + 19, c.getY() + 162, 46, 46);
        noiseToneSlider.setBounds(c.getRight() - 65, c.getY() + 162, 46, 46);
    }

    // 2. WOBBLE card layout (5 knobs: 2 upper + 3 lower)
    {
        const auto c = stripCards[1];
        wobbleOnBtn.setBounds(c.getRight() - 46, c.getY() + 6, 38, 18);
        wowDepthSlider.setBounds(c.getX() + 17, c.getY() + 50, 52, 52);
        flutterDepthSlider.setBounds(c.getRight() - 69, c.getY() + 50, 52, 52);

        const int smallSz = 42;
        const int rowY = c.getY() + 154;
        wowRateSlider.setBounds(c.getX() + 9, rowY, smallSz, smallSz);
        flutterRateSlider.setBounds(c.getCentreX() - smallSz / 2, rowY, smallSz, smallSz);
        wobbleStereoSlider.setBounds(c.getRight() - 9 - smallSz, rowY, smallSz, smallSz);
    }

    // 3. DISTORT card layout
    {
        const auto c = stripCards[2];
        satOnBtn.setBounds(c.getRight() - 46, c.getY() + 6, 38, 18);
        satModelBox.setBounds(c.getX() + 10, c.getY() + 33, c.getWidth() - 20, 22);
        satDriveSlider.setBounds(c.getCentreX() - 28, c.getY() + 74, 56, 56);
        satBiasSlider.setBounds(c.getX() + 19, c.getY() + 162, 46, 46);
        satFocusSlider.setBounds(c.getRight() - 65, c.getY() + 162, 46, 46);
    }

    // 4. DIGITAL card layout
    {
        const auto c = stripCards[3];
        digitalOnBtn.setBounds(c.getRight() - 46, c.getY() + 6, 38, 18);
        bitDepthSlider.setBounds(c.getCentreX() - 31, c.getY() + 52, 62, 62);
        srReduceSlider.setBounds(c.getX() + 18, c.getY() + 152, 48, 48);
        crushSmoothSlider.setBounds(c.getRight() - 66, c.getY() + 152, 48, 48);
    }

    // 5. MAGNETIC card layout
    {
        const auto c = stripCards[4];
        magOnBtn.setBounds(c.getRight() - 46, c.getY() + 6, 38, 18);
        dropoutsSlider.setBounds(c.getCentreX() - 31, c.getY() + 52, 62, 62);
        wearSlider.setBounds(c.getX() + 18, c.getY() + 152, 48, 48);
        stereoWearSlider.setBounds(c.getRight() - 66, c.getY() + 152, 48, 48);
    }

    // 6. SPACE card layout
    {
        const auto c = stripCards[5];
        spaceOnBtn.setBounds(c.getRight() - 46, c.getY() + 6, 38, 18);
        spaceDecaySlider.setBounds(c.getCentreX() - 30, c.getY() + 50, 60, 60);
        spaceMixSlider.setBounds(c.getCentreX() - 30, c.getY() + 144, 60, 60);
    }

    // -------------------------------------------------------------------------
    // Bottom Master Console Card (y = 496..608, h = 112)
    // -------------------------------------------------------------------------
    masterCard = { 12, 496, 1010, 112 };
    {
        const int my = masterCard.getY();
        // Hero MAGNITUDE knob
        magnitudeSlider.setBounds(masterCard.getX() + 35, my + 22, 68, 68);

        // 6 Master Strip Knobs (TONE: HPF, LPF, WIDTH | STAGE: INPUT, MIX, OUTPUT)
        const int ky = my + 32;
        const int ksz = 52;
        toneHpfSlider.setBounds(masterCard.getX() + 216, ky, ksz, ksz);
        toneLpfSlider.setBounds(masterCard.getX() + 320, ky, ksz, ksz);
        widthSlider.setBounds(masterCard.getX() + 424, ky, ksz, ksz);

        inputSlider.setBounds(masterCard.getX() + 566, ky, ksz, ksz);
        mixSlider.setBounds(masterCard.getX() + 670, ky, ksz, ksz);
        outputSlider.setBounds(masterCard.getX() + 774, ky, ksz, ksz);

        autoGainBtn.setBounds(masterCard.getRight() - 112, my + 44, 94, 28);
    }

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds());
}

void NTapeAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // -------------------------------------------------------------------------
    // Unified 46 px Header Surface
    // -------------------------------------------------------------------------
    g.setColour(kBgHeader);
    g.fillRect(0, 0, getWidth(), 46);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(46, 0.0f, static_cast<float>(getWidth()));

    drawBrandBadge(g, { 14, 4, 198, 38 }, "nTape", "VINTAGE RETRO COLOR");

    // 2x OS status badge pill in header
    {
        const auto r = osBadgeRect.toFloat().reduced(0.5f);
        g.setColour(kGold.withAlpha(0.14f));
        g.fillRoundedRectangle(r, 4.5f);
        g.setColour(kGold.withAlpha(0.60f));
        g.drawRoundedRectangle(r, 4.5f, 1.0f);
        g.setFont(makeMonoFont(9.5f, true));
        g.setColour(kGoldBright);
        g.drawText("2x OS", osBadgeRect, juce::Justification::centred);
    }

    // Subtle header vertical dividers
    g.setColour(kCardBorder.withAlpha(0.65f));
    g.drawVerticalLine(636, 11.0f, 35.0f);
    g.drawVerticalLine(728, 11.0f, 35.0f);
    g.drawVerticalLine(840, 11.0f, 35.0f);

    // Header mini status readout in center-right gap (x = 848..958)
    {
        g.setFont(makeMonoFont(9.0f, true));
        const bool agOn = nbundle::dsp::loadBool(processor.getState(), NTape::params::kAutoGain, true);
        const juce::String agStr = agOn ? ("AG " + nbundle::fmtDb(currentTelemetry.autoGainDb)) : "AG OFF";
        g.setColour(agOn ? kEmerald : kTextDim);
        g.drawText(agStr, 846, 14, 114, 18, juce::Justification::centred);
    }

    // -------------------------------------------------------------------------
    // 6 Modular Strip Cards
    // -------------------------------------------------------------------------
    auto& st = processor.getState();
    const std::array<const char*, 6> titles { "NOISE", "WOBBLE", "DISTORT", "DIGITAL", "MAGNETIC", "SPACE" };
    const std::array<juce::Colour, 6> accents { kGold, kModAccent, kCoral, kCyan, kAmber, kSky };
    const std::array<bool, 6> states {
        nbundle::dsp::loadBool(st, NTape::params::kNoiseOn, true),
        nbundle::dsp::loadBool(st, NTape::params::kWobbleOn, true),
        nbundle::dsp::loadBool(st, NTape::params::kSatOn, true),
        nbundle::dsp::loadBool(st, NTape::params::kDigitalOn, false),
        nbundle::dsp::loadBool(st, NTape::params::kMagOn, true),
        nbundle::dsp::loadBool(st, NTape::params::kSpaceOn, true)
    };

    for (int i = 0; i < 6; ++i)
    {
        const size_t idx = static_cast<size_t>(i);
        const juce::Colour topCol = states[idx] ? accents[idx] : juce::Colour(0xff2c3340);
        nbundle::drawCard(g, stripCards[idx], titles[idx], topCol);
    }

    // Draw knob readouts for all 6 modules
    // 1. NOISE
    nbundle::drawKnobReadout(g, noiseLevelSlider,  "LEVEL",  nbundle::fmtPct(noiseLevelSlider.getValue()));
    nbundle::drawKnobReadout(g, noiseFollowSlider, "FOLLOW", nbundle::fmtPct(noiseFollowSlider.getValue()));
    nbundle::drawKnobReadout(g, noiseToneSlider,   "TONE",   fmtSignedPct(noiseToneSlider.getValue()));

    // 2. WOBBLE
    nbundle::drawKnobReadout(g, wowDepthSlider,     "WOW",    nbundle::fmtPct(wowDepthSlider.getValue()));
    nbundle::drawKnobReadout(g, flutterDepthSlider, "FLUTTER",nbundle::fmtPct(flutterDepthSlider.getValue()));
    nbundle::drawKnobReadout(g, wowRateSlider,      "W.RATE", fmtRate(wowRateSlider.getValue()));
    nbundle::drawKnobReadout(g, flutterRateSlider,  "F.RATE", fmtRate(flutterRateSlider.getValue()));
    nbundle::drawKnobReadout(g, wobbleStereoSlider, "STEREO", nbundle::fmtPct(wobbleStereoSlider.getValue()));

    // 3. DISTORT
    nbundle::drawKnobReadout(g, satDriveSlider, "DRIVE", nbundle::fmtPct(satDriveSlider.getValue()));
    nbundle::drawKnobReadout(g, satBiasSlider,  "BIAS",  fmtSignedPct(satBiasSlider.getValue()));
    nbundle::drawKnobReadout(g, satFocusSlider, "FOCUS", nbundle::fmtPct(satFocusSlider.getValue()));

    // 4. DIGITAL
    nbundle::drawKnobReadout(g, bitDepthSlider,    "BITS",   fmtBits(bitDepthSlider.getValue()));
    nbundle::drawKnobReadout(g, srReduceSlider,    "RATE",   fmtHzShort(srReduceSlider.getValue()));
    nbundle::drawKnobReadout(g, crushSmoothSlider, "SMOOTH", nbundle::fmtPct(crushSmoothSlider.getValue()));

    // 5. MAGNETIC
    nbundle::drawKnobReadout(g, dropoutsSlider,   "DROPOUTS", nbundle::fmtPct(dropoutsSlider.getValue()));
    nbundle::drawKnobReadout(g, wearSlider,       "WEAR",     nbundle::fmtPct(wearSlider.getValue()));
    nbundle::drawKnobReadout(g, stereoWearSlider, "STEREO",   nbundle::fmtPct(stereoWearSlider.getValue()));

    // 6. SPACE
    nbundle::drawKnobReadout(g, spaceDecaySlider, "DECAY", fmtSec(spaceDecaySlider.getValue()));
    nbundle::drawKnobReadout(g, spaceMixSlider,   "MIX",   nbundle::fmtPct(spaceMixSlider.getValue()));

    // -------------------------------------------------------------------------
    // Bottom Master Console Card
    // -------------------------------------------------------------------------
    nbundle::drawCard(g, masterCard, {}, kGold);

    // Master section subtitles & dividers
    {
        const int my = masterCard.getY();
        g.setFont(makeUiFont(8.5f, true));
        g.setColour(kGold);
        g.drawText("MASTER MACRO", masterCard.getX() + 114, my + 34, 86, 14, juce::Justification::centredLeft);
        g.setFont(makeUiFont(8.0f, false));
        g.setColour(kTextMuted);
        g.drawText("Scales all 6", masterCard.getX() + 114, my + 50, 86, 12, juce::Justification::centredLeft);
        g.drawText("retro engines", masterCard.getX() + 114, my + 62, 86, 12, juce::Justification::centredLeft);

        g.setColour(kCardBorder.withAlpha(0.75f));
        g.drawVerticalLine(masterCard.getX() + 196, static_cast<float>(my + 16), static_cast<float>(masterCard.getBottom() - 16));
        g.drawVerticalLine(masterCard.getX() + 532, static_cast<float>(my + 16), static_cast<float>(masterCard.getBottom() - 16));

        g.setFont(makeUiFont(8.5f, true));
        g.setColour(kTextDim);
        g.drawText("TONE & STEREO", masterCard.getX() + 210, my + 6, 140, 12, juce::Justification::centredLeft);
        g.drawText("OUTPUT STAGE",  masterCard.getX() + 556, my + 6, 140, 12, juce::Justification::centredLeft);
    }

    nbundle::drawKnobReadout(g, magnitudeSlider, "MAGNITUDE", nbundle::fmtPct(magnitudeSlider.getValue()));
    nbundle::drawKnobReadout(g, toneHpfSlider,   "HPF",       fmtHzShort(toneHpfSlider.getValue()));
    nbundle::drawKnobReadout(g, toneLpfSlider,   "LPF",       fmtHzShort(toneLpfSlider.getValue()));
    nbundle::drawKnobReadout(g, widthSlider,     "WIDTH",     nbundle::fmtPct(widthSlider.getValue()));
    nbundle::drawKnobReadout(g, inputSlider,     "INPUT",     nbundle::fmtDb(inputSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,       "MIX",       nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider,    "OUTPUT",    nbundle::fmtDb(outputSlider.getValue()));
}

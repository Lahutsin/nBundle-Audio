#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseW = 980;
constexpr int kBaseH = 660;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

float freqToNormX(float hz) noexcept
{
    const float f = std::clamp(hz, 20.0f, 20000.0f);
    return std::log10(f / 20.0f) / 3.0f; // log10(20000 / 20) = 3.0
}
} // namespace

//==============================================================================
// PhaseOledDisplay
//==============================================================================
PhaseOledDisplay::PhaseOledDisplay(NPhaseAudioProcessor& proc)
    : processor(proc)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void PhaseOledDisplay::updateData(const NPhase::PhaseTelemetry& telemetry, const NPhase::DisplayCurves& curves)
{
    latestTelemetry = telemetry;
    latestCurves = curves;
    repaint();
}

juce::Rectangle<float> PhaseOledDisplay::getTabRect(int idx) const
{
    const float w = 78.0f;
    const float startX = static_cast<float>(getWidth()) - 14.0f - 3.0f * (w + 4.0f);
    return { startX + static_cast<float>(idx) * (w + 4.0f), 36.0f, w, 18.0f };
}

void PhaseOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto pt = e.position;
    for (int i = 0; i < 3; ++i)
    {
        if (getTabRect(i).contains(pt))
        {
            viewMode = static_cast<ViewMode>(i);
            repaint();
            return;
        }
    }
}

void PhaseOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();

    // Recessed OLED well
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(b, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(b.reduced(0.5f), 7.0f, 1.0f);

    auto& apvts = processor.getState();
    const bool phaseFixOn = nbundle::dsp::loadBool(apvts, NPhase::params::kPhaseFix, true);
    const float lowLimHz  = nbundle::dsp::loadFloat(apvts, NPhase::params::kLowLimitHz, 40.0f);
    const float highLimHz = nbundle::dsp::loadFloat(apvts, NPhase::params::kHighLimitHz, 20000.0f);

    // Top OLED status strip (y = 7..28)
    {
        juce::String statusStr;
        juce::Colour statusCol = kTextMuted;
        if (latestTelemetry.isCalibrating)
        {
            statusStr = "CALIBRATING FARINA SWEEP (" + juce::String(static_cast<int>(latestTelemetry.calibrationProgress * 100.0f))
                      + juce::String::fromUTF8("%) \xe2\x80\x94 OUTPUT MUTED");
            statusCol = kGold;
        }
        else if (latestTelemetry.driftDetected)
        {
            statusStr = juce::String::fromUTF8("CHAIN MODIFIED (DRIFT) \xe2\x80\x94 CLICK CALIBRATE TO UPDATE");
            statusCol = kAmber;
        }
        else if (latestTelemetry.hasMeasurement)
        {
            statusStr = latestTelemetry.usedSweepCalibration
                ? (latestTelemetry.isLocked ? "CALIBRATED (FARINA SWEEP)  |  LOCKED" : "CALIBRATED (FARINA SWEEP)")
                : (latestTelemetry.isLocked ? "LIVE LEARNED  |  LOCKED" : "LIVE AUTO-LEARN ACTIVE");
            statusCol = phaseFixOn ? kEmerald : kAmber;
        }
        else
        {
            const int nFx = processor.getHostChain().getSlotCount();
            statusStr = (nFx > 0)
                ? ("RACK READY (" + juce::String(nFx) + juce::String::fromUTF8(" FX) \xe2\x80\x94 PLAY AUDIO OR CLICK CALIBRATE"))
                : juce::String::fromUTF8("RACK EMPTY \xe2\x80\x94 ADD AU / VST3 PLUGINS BELOW TO LINEARIZE PHASE");
            statusCol = (nFx > 0) ? kGold : kTextMuted;
        }

        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(statusCol);
        g.drawText(statusStr, 14, 7, 430, 18, juce::Justification::centredLeft);

        juce::String metricsStr;
        if (latestTelemetry.hasMeasurement)
        {
            const auto degSym = juce::String::fromUTF8("\xc2\xb0");
            metricsStr = "ERR: " + juce::String(latestTelemetry.phaseRmsBeforeDeg, 1) + degSym + " -> "
                       + juce::String(latestTelemetry.phaseRmsAfterDeg, 1) + degSym + "   |   GD: "
                       + juce::String(latestTelemetry.maxGdBeforeMs, 1) + " -> "
                       + juce::String(latestTelemetry.maxGdAfterMs, 1) + " ms   |   COH: "
                       + juce::String(static_cast<int>(std::round(latestTelemetry.meanCoherence * 100.0f))) + "%";
        }
        else
        {
            const int totalLat = latestTelemetry.chainLatencySamples + latestTelemetry.firLatencySamples;
            const double latMs = (static_cast<double>(totalLat) / std::max(8000.0, latestTelemetry.sampleRate)) * 1000.0;
            metricsStr = "TOTAL PDC: " + juce::String(totalLat) + " smp (" + juce::String(latMs, 1) + " ms)";
        }
        g.setColour(latestTelemetry.hasMeasurement ? kTextMain : kTextMuted);
        g.drawText(metricsStr, 446, 7, getWidth() - 460, 18, juce::Justification::centredRight);

        g.setColour(kCardBorder.withAlpha(0.75f));
        g.drawHorizontalLine(29, 10.0f, b.getWidth() - 10.0f);
    }

    // View mode tabs (PHASE / GROUP DELAY / IMPULSE)
    const std::array<const char*, 3> tabNames { "PHASE", "GROUP DLY", "IMPULSE" };
    for (int i = 0; i < 3; ++i)
    {
        const auto tr = getTabRect(i);
        const bool active = (static_cast<int>(viewMode) == i);
        g.setColour(active ? kGold.withAlpha(0.22f) : kCtrlBg);
        g.fillRoundedRectangle(tr, 3.5f);
        g.setColour(active ? kGold : kCardBorder);
        g.drawRoundedRectangle(tr, 3.5f, 1.0f);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(active ? kGoldBright : kTextMuted);
        g.drawText(tabNames[static_cast<size_t>(i)], tr, juce::Justification::centred);
    }

    // Legend (left side of plot header)
    {
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kCoral);
        g.fillRoundedRectangle(16.0f, 42.0f, 12.0f, 3.0f, 1.5f);
        g.drawText("BEFORE (RAW CHAIN)", 33, 36, 130, 16, juce::Justification::centredLeft);

        g.setColour(kEmerald);
        g.fillRoundedRectangle(172.0f, 42.0f, 12.0f, 3.0f, 1.5f);
        g.drawText("AFTER (LINEARIZED)", 189, 36, 130, 16, juce::Justification::centredLeft);

        if (viewMode != ViewMode::Impulse)
        {
            g.setColour(kSky.withAlpha(0.55f));
            g.fillRoundedRectangle(328.0f, 40.0f, 10.0f, 8.0f, 2.0f);
            g.setColour(kTextMuted);
            g.drawText("COHERENCE", 343, 36, 80, 16, juce::Justification::centredLeft);
        }
        else
        {
            g.setColour(kTextMuted);
            g.drawText("WINDOW: +/-96 SAMPLES AROUND PEAK", 328, 36, 220, 16, juce::Justification::centredLeft);
        }
    }

    // Main Plot Area
    const juce::Rectangle<float> plot(44.0f, 58.0f, b.getWidth() - 58.0f, b.getHeight() - 78.0f);
    g.setColour(kBgObsidian.withAlpha(0.75f));
    g.fillRoundedRectangle(plot, 5.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(plot, 5.0f, 1.0f);

    const float midY = plot.getCentreY();

    if (viewMode == ViewMode::Phase || viewMode == ViewMode::GroupDelay)
    {
        // Frequency grid lines
        constexpr std::array<float, 9> kFreqTicks { 30.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
        constexpr std::array<const char*, 9> kFreqLabels { "30", "50", "100", "200", "500", "1k", "2k", "5k", "10k" };

        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        for (size_t i = 0; i < kFreqTicks.size(); ++i)
        {
            const float x = plot.getX() + freqToNormX(kFreqTicks[i]) * plot.getWidth();
            g.setColour(kCardBorder.withAlpha(0.45f));
            g.drawVerticalLine(static_cast<int>(x), plot.getY() + 1.0f, plot.getBottom() - 1.0f);
            g.setColour(kTextDim);
            g.drawText(kFreqLabels[i], static_cast<int>(x) - 16, static_cast<int>(plot.getBottom()) + 2, 32, 13, juce::Justification::centred);
        }

        // Horizontal grid lines
        const bool isPhase = (viewMode == ViewMode::Phase);
        const float maxVal = isPhase ? 180.0f : 12.0f;
        const std::array<float, 5> yTicks = isPhase
            ? std::array<float, 5> { -180.0f, -90.0f, 0.0f, 90.0f, 180.0f }
            : std::array<float, 5> { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f };

        for (float v : yTicks)
        {
            const float y = midY - (v / maxVal) * (plot.getHeight() * 0.45f);
            g.setColour(v == 0.0f ? kBorderLight.withAlpha(0.8f) : kCardBorder.withAlpha(0.35f));
            g.drawHorizontalLine(static_cast<int>(y), plot.getX() + 1.0f, plot.getRight() - 1.0f);

            g.setColour(kTextDim);
            const juce::String lbl = isPhase
                ? (juce::String(static_cast<int>(v)) + juce::String::fromUTF8("\xc2\xb0"))
                : (juce::String(static_cast<int>(v)) + "ms");
            g.drawText(lbl, 4, static_cast<int>(y) - 6, 36, 12, juce::Justification::centredRight);
        }

        // Focus range shade (outside LowLimit .. HighLimit)
        const float xLow  = plot.getX() + freqToNormX(lowLimHz) * plot.getWidth();
        const float xHigh = plot.getX() + freqToNormX(highLimHz) * plot.getWidth();
        g.setColour(kBgObsidian.withAlpha(0.48f));
        if (xLow > plot.getX() + 1.0f)
            g.fillRect(plot.getX() + 1.0f, plot.getY() + 1.0f, xLow - plot.getX() - 1.0f, plot.getHeight() - 2.0f);
        if (xHigh < plot.getRight() - 1.0f)
            g.fillRect(xHigh, plot.getY() + 1.0f, plot.getRight() - xHigh - 1.0f, plot.getHeight() - 2.0f);

        g.setColour(kGold.withAlpha(0.40f));
        g.drawVerticalLine(static_cast<int>(xLow), plot.getY() + 2.0f, plot.getBottom() - 2.0f);
        g.drawVerticalLine(static_cast<int>(xHigh), plot.getY() + 2.0f, plot.getBottom() - 2.0f);

        if (latestCurves.valid)
        {
            // Coherence background fill
            juce::Path cohFill;
            cohFill.startNewSubPath(plot.getX(), plot.getBottom());
            for (int i = 0; i < NPhase::DisplayCurves::kFreqPoints; ++i)
            {
                const float px = plot.getX() + freqToNormX(latestCurves.freqHz[static_cast<size_t>(i)]) * plot.getWidth();
                const float c = std::clamp(latestCurves.coherence[static_cast<size_t>(i)], 0.0f, 1.0f);
                const float py = plot.getBottom() - c * (plot.getHeight() * 0.22f);
                cohFill.lineTo(px, py);
            }
            cohFill.lineTo(plot.getRight(), plot.getBottom());
            cohFill.closeSubPath();
            g.setColour(kSky.withAlpha(0.14f));
            g.fillPath(cohFill);

            auto strokeFreqCurve = [&](const std::array<float, NPhase::DisplayCurves::kFreqPoints>& vals,
                                       juce::Colour col, float thickness, bool breakOnWrap)
            {
                juce::Path path;
                bool started = false;
                float prevVal = 0.0f;
                for (int i = 0; i < NPhase::DisplayCurves::kFreqPoints; ++i)
                {
                    const float px = plot.getX() + freqToNormX(latestCurves.freqHz[static_cast<size_t>(i)]) * plot.getWidth();
                    const float rawV = vals[static_cast<size_t>(i)];
                    const float clamped = std::clamp(rawV, -maxVal, maxVal);
                    const float py = midY - (clamped / maxVal) * (plot.getHeight() * 0.45f);
                    if (!started || (breakOnWrap && std::abs(rawV - prevVal) > 200.0f))
                    {
                        path.startNewSubPath(px, py);
                        started = true;
                    }
                    else
                    {
                        path.lineTo(px, py);
                    }
                    prevVal = rawV;
                }
                g.setColour(col);
                g.strokePath(path, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };

            if (isPhase)
            {
                strokeFreqCurve(latestCurves.phaseBeforeDeg, kCoral.withAlpha(0.88f), 1.6f, true);
                strokeFreqCurve(latestCurves.phaseAfterDeg, phaseFixOn ? kEmerald : kTextDim, 2.1f, true);
            }
            else
            {
                strokeFreqCurve(latestCurves.gdBeforeMs, kCoral.withAlpha(0.88f), 1.6f, false);
                strokeFreqCurve(latestCurves.gdAfterMs, phaseFixOn ? kEmerald : kTextDim, 2.1f, false);
            }
        }
    }
    else
    {
        // Impulse Response (Before vs After, +/- 96 samples around peak)
        const float midX = plot.getCentreX();
        g.setColour(kBorderLight.withAlpha(0.7f));
        g.drawHorizontalLine(static_cast<int>(midY), plot.getX() + 1.0f, plot.getRight() - 1.0f);
        g.drawVerticalLine(static_cast<int>(midX), plot.getY() + 1.0f, plot.getBottom() - 1.0f);

        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(kTextDim);
        g.drawText("-96", static_cast<int>(plot.getX()), static_cast<int>(plot.getBottom()) + 2, 32, 13, juce::Justification::centredLeft);
        g.drawText("0 (PEAK)", static_cast<int>(midX) - 30, static_cast<int>(plot.getBottom()) + 2, 60, 13, juce::Justification::centred);
        g.drawText("+96", static_cast<int>(plot.getRight()) - 32, static_cast<int>(plot.getBottom()) + 2, 32, 13, juce::Justification::centredRight);
        g.drawText("+1.0", 4, static_cast<int>(plot.getY()) + 2, 36, 12, juce::Justification::centredRight);
        g.drawText("0.0",  4, static_cast<int>(midY) - 6, 36, 12, juce::Justification::centredRight);
        g.drawText("-1.0", 4, static_cast<int>(plot.getBottom()) - 14, 36, 12, juce::Justification::centredRight);

        if (latestCurves.valid)
        {
            auto strokeImp = [&](const std::array<float, NPhase::DisplayCurves::kImpulsePoints>& imp,
                                 juce::Colour col, float thickness)
            {
                juce::Path p;
                for (int i = 0; i < NPhase::DisplayCurves::kImpulsePoints; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(NPhase::DisplayCurves::kImpulsePoints - 1);
                    const float px = plot.getX() + t * plot.getWidth();
                    const float v = std::clamp(imp[static_cast<size_t>(i)], -1.0f, 1.0f);
                    const float py = midY - v * (plot.getHeight() * 0.45f);
                    if (i == 0) p.startNewSubPath(px, py);
                    else        p.lineTo(px, py);
                }
                g.setColour(col);
                g.strokePath(p, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };

            strokeImp(latestCurves.impulseBefore, kCoral.withAlpha(0.82f), 1.5f);
            strokeImp(latestCurves.impulseAfter, phaseFixOn ? kEmerald : kTextDim, 2.0f);
        }
    }

    // Visual calibration progress overlay bar inside OLED during Farina Sweep
    if (latestTelemetry.isCalibrating)
    {
        const auto barBg = juce::Rectangle<float>(plot.getX() + 24.0f, plot.getCentreY() - 16.0f, plot.getWidth() - 48.0f, 32.0f);
        g.setColour(kBgObsidian.withAlpha(0.92f));
        g.fillRoundedRectangle(barBg, 6.0f);
        g.setColour(kGold);
        g.drawRoundedRectangle(barBg, 6.0f, 1.2f);

        const auto fillArea = barBg.reduced(4.0f);
        const float prog = std::clamp(latestTelemetry.calibrationProgress, 0.0f, 1.0f);
        g.setColour(kGold.withAlpha(0.30f));
        g.fillRoundedRectangle(fillArea.withWidth(fillArea.getWidth() * prog), 4.0f);

        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.setColour(kGoldBright);
        g.drawText("MEASURING PHASE RESPONSE (MUTED LOG-SWEEP)  " + juce::String(static_cast<int>(prog * 100.0f)) + "%",
                   barBg, juce::Justification::centred);
    }
}

//==============================================================================
// RackListComponent
//==============================================================================
RackListComponent::RackListComponent(NPhaseAudioProcessor& proc, std::function<void()> onChangedCb)
    : processor(proc), onChanged(std::move(onChangedCb))
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    refreshSlots();
}

void RackListComponent::refreshSlots()
{
    cachedSlots = processor.getHostChain().getSlotUiInfo();
    const int rowH = 36;
    const int minH = 200;
    const int totalH = std::max(minH, static_cast<int>(cachedSlots.size()) * (rowH + 4) + 8);
    if (getHeight() != totalH)
        setSize(std::max(100, getWidth()), totalH);
    repaint();
}

RackListComponent::RowBounds RackListComponent::getRowBounds(int rowIdx) const
{
    const int rowH = 36;
    const int y = 4 + rowIdx * (rowH + 4);
    const int w = getWidth() - 8;
    RowBounds rb;
    rb.row    = { 4, y, w, rowH };
    rb.bypBtn = { 10, y + 6, 46, 24 };
    rb.delBtn = { w - 24, y + 6, 22, 24 };
    rb.dnBtn  = { w - 48, y + 6, 20, 24 };
    rb.upBtn  = { w - 70, y + 6, 20, 24 };
    rb.uiBtn  = { w - 108, y + 6, 34, 24 };
    return rb;
}

void RackListComponent::mouseMove(const juce::MouseEvent& e)
{
    int nextHover = -1;
    for (int i = 0; i < static_cast<int>(cachedSlots.size()); ++i)
    {
        if (getRowBounds(i).row.contains(e.getPosition()))
        {
            nextHover = i;
            break;
        }
    }
    if (nextHover != hoveredRow)
    {
        hoveredRow = nextHover;
        repaint();
    }
}

void RackListComponent::mouseExit(const juce::MouseEvent&)
{
    if (hoveredRow != -1)
    {
        hoveredRow = -1;
        repaint();
    }
}

void RackListComponent::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kSurfaceWell);

    if (cachedSlots.empty())
    {
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("EFFECT RACK IS EMPTY", 12, 64, getWidth() - 24, 18, juce::Justification::centred);
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.setColour(kTextDim);
        g.drawFittedText("Click  + ADD PLUGIN  to load any AU / VST3 effects.\nnPhase measures the whole chain and transparently aligns its phase.",
                         juce::Rectangle<int>(20, 86, getWidth() - 40, 44),
                         juce::Justification::centred, 2);
        return;
    }

    for (int i = 0; i < static_cast<int>(cachedSlots.size()); ++i)
    {
        const auto& s = cachedSlots[static_cast<size_t>(i)];
        const auto rb = getRowBounds(i);
        const bool isHover = (i == hoveredRow);

        g.setColour(s.bypassed ? kCardBg.withAlpha(0.45f) : (isHover ? kCardTop.brighter(0.06f) : kCardTop));
        g.fillRoundedRectangle(rb.row.toFloat(), 5.0f);
        g.setColour(s.bypassed ? kCardBorder : (isHover ? kGold.withAlpha(0.55f) : kBorderLight));
        g.drawRoundedRectangle(rb.row.toFloat().reduced(0.5f), 5.0f, 1.0f);

        auto drawMiniBtn = [&](juce::Rectangle<int> r, const juce::String& txt, bool active, juce::Colour accent)
        {
            g.setColour(active ? accent.withAlpha(0.24f) : kCtrlBg);
            g.fillRoundedRectangle(r.toFloat(), 3.5f);
            g.setColour(active ? accent : kCardBorder);
            g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 3.5f, 1.0f);
            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            g.setColour(active ? accent.brighter(0.18f) : kTextMuted);
            g.drawText(txt, r, juce::Justification::centred);
        };

        // Prominent ON / OFF slot toggle with LED indicator dot
        {
            const bool active = !s.bypassed;
            g.setColour(active ? kEmerald.withAlpha(0.22f) : kCtrlBg);
            g.fillRoundedRectangle(rb.bypBtn.toFloat(), 4.0f);
            g.setColour(active ? kEmerald : kCardBorder);
            g.drawRoundedRectangle(rb.bypBtn.toFloat().reduced(0.5f), 4.0f, 1.0f);

            const float dotY = static_cast<float>(rb.bypBtn.getCentreY()) - 3.0f;
            g.setColour(active ? kEmerald : kTextDim.withAlpha(0.55f));
            g.fillEllipse(static_cast<float>(rb.bypBtn.getX() + 6), dotY, 6.0f, 6.0f);

            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            g.setColour(active ? kEmerald.brighter(0.25f) : kTextDim);
            g.drawText(active ? "ON" : "OFF", rb.bypBtn.withTrimmedLeft(13), juce::Justification::centred);
        }

        drawMiniBtn(rb.uiBtn,  "UI", s.editorOpen, kGold);
        drawMiniBtn(rb.upBtn,  "^", false, kSky);
        drawMiniBtn(rb.dnBtn,  "v", false, kSky);
        drawMiniBtn(rb.delBtn, "X", false, kRedAlert);

        const int textLeft = rb.bypBtn.getRight() + 8;
        const int textRight = rb.uiBtn.getX() - 8;

        const bool isAu = s.formatTag == "AU";
        const juce::Rectangle<int> tagRect(textLeft, rb.row.getY() + 10, 34, 16);
        const juce::Colour tagCol = s.bypassed ? kTextDim : (isAu ? kGold : kSky);
        g.setColour(tagCol.withAlpha(0.16f));
        g.fillRoundedRectangle(tagRect.toFloat(), 3.0f);
        g.setColour(tagCol.withAlpha(0.75f));
        g.drawRoundedRectangle(tagRect.toFloat(), 3.0f, 0.8f);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.drawText(s.formatTag, tagRect, juce::Justification::centred);

        const int nameLeft = tagRect.getRight() + 7;
        const int latW = (s.latencySamples > 0) ? 54 : 0;
        const juce::Rectangle<int> nameRect(nameLeft, rb.row.getY() + 5, std::max(20, textRight - nameLeft - latW), 26);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.setColour(s.bypassed ? kTextDim : kTextMain);
        g.drawFittedText(juce::String(i + 1) + ". " + s.name, nameRect, juce::Justification::centredLeft, 1, 0.85f);

        if (s.bypassed)
        {
            g.setColour(kTextDim.withAlpha(0.65f));
            const int strikeY = nameRect.getCentreY();
            g.drawHorizontalLine(strikeY, static_cast<float>(nameRect.getX()), static_cast<float>(nameRect.getX() + std::min(nameRect.getWidth(), 140)));
        }

        if (s.latencySamples > 0)
        {
            g.setFont(juce::Font(juce::FontOptions(8.5f)));
            g.setColour(s.bypassed ? kTextDim : kAmber);
            g.drawText(juce::String(s.latencySamples) + " smp",
                       textRight - latW, rb.row.getY() + 5, latW, 26, juce::Justification::centredRight);
        }
    }
}

void RackListComponent::mouseDown(const juce::MouseEvent& e)
{
    const auto pt = e.getPosition();
    auto& chain = processor.getHostChain();

    // Screen bounds of the nPhase top-level window so hosted plugin UIs always open BESIDE nPhase!
    juce::Rectangle<int> anchorBounds;
    if (auto* top = getTopLevelComponent())
        anchorBounds = top->getScreenBounds();

    for (int i = 0; i < static_cast<int>(cachedSlots.size()); ++i)
    {
        const auto rb = getRowBounds(i);
        if (!rb.row.contains(pt))
            continue;

        if (rb.bypBtn.contains(pt))
        {
            chain.setSlotBypassed(i, !cachedSlots[static_cast<size_t>(i)].bypassed);
            processor.notifyChainModified();
            refreshSlots();
            if (onChanged) onChanged();
            return;
        }
        if (rb.uiBtn.contains(pt))
        {
            chain.toggleSlotEditor(i, anchorBounds);
            refreshSlots();
            return;
        }
        if (rb.upBtn.contains(pt))
        {
            if (chain.moveSlot(i, i - 1))
            {
                processor.notifyChainModified();
                refreshSlots();
                if (onChanged) onChanged();
            }
            return;
        }
        if (rb.dnBtn.contains(pt))
        {
            if (chain.moveSlot(i, i + 1))
            {
                processor.notifyChainModified();
                refreshSlots();
                if (onChanged) onChanged();
            }
            return;
        }
        if (rb.delBtn.contains(pt))
        {
            if (chain.removeSlot(i))
            {
                processor.notifyChainModified();
                refreshSlots();
                if (onChanged) onChanged();
            }
            return;
        }

        // Clicking plugin name opens its native UI beside nPhase
        chain.toggleSlotEditor(i, anchorBounds);
        refreshSlots();
        return;
    }
}

//==============================================================================
// PluginPickerOverlay
//==============================================================================
PluginPickerOverlay::PluginPickerOverlay(NPhase::PluginCatalog& catalogRef,
                                         std::function<void(const juce::PluginDescription&)> onAddCallback,
                                         std::function<void()> onCloseCallback)
    : catalog(catalogRef), onAdd(std::move(onAddCallback)), onClose(std::move(onCloseCallback))
{
    using namespace nbundle::theme;
    setInterceptsMouseClicks(true, true);

    searchBox.setTextToShowWhenEmpty("Search AU / VST3 plugin or manufacturer...", kTextMuted);
    searchBox.setFont(juce::Font(juce::FontOptions(13.0f)));
    searchBox.setColour(juce::TextEditor::backgroundColourId, kSurfaceWell);
    searchBox.setColour(juce::TextEditor::outlineColourId, kCardBorder);
    searchBox.setColour(juce::TextEditor::focusedOutlineColourId, kGold);
    searchBox.setColour(juce::TextEditor::textColourId, kTextMain);
    searchBox.setIndents(8, 5);
    searchBox.addListener(this);
    addAndMakeVisible(searchBox);

    auto setupFmtBtn = [this](juce::TextButton& b, int idx, const juce::String& accent)
    {
        b.getProperties().set("accent", accent);
        b.onClick = [this, idx]
        {
            formatFilter = idx;
            fmtAllBtn.setToggleState(idx == 0, juce::dontSendNotification);
            fmtAuBtn.setToggleState(idx == 1, juce::dontSendNotification);
            fmtVstBtn.setToggleState(idx == 2, juce::dontSendNotification);
            refreshList();
        };
        addAndMakeVisible(b);
    };
    setupFmtBtn(fmtAllBtn, 0, "eab354");
    setupFmtBtn(fmtAuBtn,  1, "eab354");
    setupFmtBtn(fmtVstBtn, 2, "4ea8e8");
    fmtAllBtn.setToggleState(true, juce::dontSendNotification);

    scanBtn.getProperties().set("accent", "42c288");
    scanBtn.onClick = [this]
    {
        if (catalog.isScanning())
            catalog.cancelScan();
        else
            catalog.startScan(false);
        refreshList();
    };
    addAndMakeVisible(scanBtn);

    addBtn.getProperties().set("accent", "eab354");
    addBtn.getProperties().set("solidOn", true);
    addBtn.setToggleState(true, juce::dontSendNotification);
    addBtn.onClick = [this] { addSelectedRow(); };
    addAndMakeVisible(addBtn);

    closeBtn.onClick = [this] { close(); };
    addAndMakeVisible(closeBtn);

    listBox.setModel(this);
    listBox.setRowHeight(26);
    listBox.setColour(juce::ListBox::backgroundColourId, kSurfaceWell);
    listBox.setColour(juce::ListBox::outlineColourId, kCardBorder);
    addAndMakeVisible(listBox);
}

void PluginPickerOverlay::open()
{
    refreshList();
    setVisible(true);
    toFront(true);
    searchBox.grabKeyboardFocus();
}

void PluginPickerOverlay::close()
{
    setVisible(false);
    if (onClose)
        onClose();
}

void PluginPickerOverlay::refreshList()
{
    const auto all = catalog.getAvailableEffectPlugins(searchBox.getText());
    filteredPlugins.clear();
    for (const auto& d : all)
    {
        if (formatFilter == 1 && !d.pluginFormatName.containsIgnoreCase("AudioUnit"))
            continue;
        if (formatFilter == 2 && !d.pluginFormatName.containsIgnoreCase("VST3"))
            continue;
        filteredPlugins.push_back(d);
    }

    scanBtn.setButtonText(catalog.isScanning() ? "STOP SCAN" : "SCAN PLUGINS");
    if (catalog.isScanning())
        statusMsg = catalog.getScanStatusText();
    else if (filteredPlugins.empty())
        statusMsg = juce::String::fromUTF8("No plugins cached yet \xe2\x80\x94 click SCAN PLUGINS to discover installed AU / VST3 effects.");
    else
        statusMsg = juce::String(static_cast<int>(filteredPlugins.size())) + juce::String::fromUTF8(" effects available \xe2\x80\x94 double-click to add to rack");

    listBox.updateContent();
    if (!filteredPlugins.empty() && listBox.getSelectedRow() < 0)
        listBox.selectRow(0);
    repaint();
}

int PluginPickerOverlay::getNumRows()
{
    return static_cast<int>(filteredPlugins.size());
}

void PluginPickerOverlay::paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    using namespace nbundle::theme;
    if (rowNumber < 0 || rowNumber >= static_cast<int>(filteredPlugins.size()))
        return;

    const auto& d = filteredPlugins[static_cast<size_t>(rowNumber)];
    if (rowIsSelected)
    {
        g.setColour(kGold.withAlpha(0.20f));
        g.fillRoundedRectangle(2.0f, 1.0f, static_cast<float>(width - 4), static_cast<float>(height - 2), 4.0f);
    }
    else if (rowNumber % 2 == 1)
    {
        g.setColour(kCardBg.withAlpha(0.45f));
        g.fillRect(0, 0, width, height);
    }

    const bool isAu = d.pluginFormatName.containsIgnoreCase("AudioUnit");
    const juce::Colour tagCol = isAu ? kGold : kSky;
    const juce::Rectangle<int> tagRect(8, 5, 36, height - 10);
    g.setColour(tagCol.withAlpha(0.18f));
    g.fillRoundedRectangle(tagRect.toFloat(), 3.0f);
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(tagCol);
    g.drawText(isAu ? "AU" : "VST3", tagRect, juce::Justification::centred);

    g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    g.setColour(rowIsSelected ? kGoldBright : kTextMain);
    g.drawText(d.name, 52, 0, width - 260, height, juce::Justification::centredLeft, true);

    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    g.setColour(kTextMuted);
    g.drawText(d.manufacturerName, width - 204, 0, 194, height, juce::Justification::centredRight, true);
}

void PluginPickerOverlay::listBoxItemClicked(int row, const juce::MouseEvent&)
{
    listBox.selectRow(row);
}

void PluginPickerOverlay::listBoxItemDoubleClicked(int row, const juce::MouseEvent&)
{
    listBox.selectRow(row);
    addSelectedRow();
}

void PluginPickerOverlay::textEditorTextChanged(juce::TextEditor&)
{
    refreshList();
}

void PluginPickerOverlay::textEditorReturnKeyPressed(juce::TextEditor&)
{
    addSelectedRow();
}

void PluginPickerOverlay::addSelectedRow()
{
    const int row = listBox.getSelectedRow();
    if (row < 0 || row >= static_cast<int>(filteredPlugins.size()))
        return;

    const auto desc = filteredPlugins[static_cast<size_t>(row)];
    if (onAdd)
        onAdd(desc);
    close();
}

void PluginPickerOverlay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian.withAlpha(0.86f));

    const auto panel = getLocalBounds().reduced(70, 48).toFloat();
    g.setColour(kCardBg);
    g.fillRoundedRectangle(panel, 8.0f);
    g.setColour(kGold.withAlpha(0.65f));
    g.drawRoundedRectangle(panel, 8.0f, 1.2f);

    g.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    g.setColour(kGold);
    g.drawText("ADD EFFECT PLUGIN TO nPhase RACK",
               static_cast<int>(panel.getX()) + 16, static_cast<int>(panel.getY()) + 12,
               400, 22, juce::Justification::centredLeft);

    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    g.setColour(kTextMuted);
    g.drawText(statusMsg,
               static_cast<int>(panel.getX()) + 16, static_cast<int>(panel.getBottom()) - 32,
               static_cast<int>(panel.getWidth()) - 180, 20, juce::Justification::centredLeft, true);
}

void PluginPickerOverlay::resized()
{
    const auto panel = getLocalBounds().reduced(70, 48);
    closeBtn.setBounds(panel.getRight() - 78, panel.getY() + 10, 64, 24);
    scanBtn.setBounds(panel.getRight() - 190, panel.getY() + 10, 104, 24);

    searchBox.setBounds(panel.getX() + 16, panel.getY() + 44, panel.getWidth() - 186, 28);
    fmtAllBtn.setBounds(panel.getRight() - 162, panel.getY() + 44, 44, 28);
    fmtAuBtn.setBounds(panel.getRight() - 114, panel.getY() + 44, 44, 28);
    fmtVstBtn.setBounds(panel.getRight() - 66, panel.getY() + 44, 50, 28);

    listBox.setBounds(panel.getX() + 16, panel.getY() + 82, panel.getWidth() - 32, panel.getHeight() - 126);
    addBtn.setBounds(panel.getRight() - 146, panel.getBottom() - 34, 130, 24);
}

//==============================================================================
// NPhaseAudioProcessorEditor
//==============================================================================
NPhaseAudioProcessorEditor::NPhaseAudioProcessorEditor(NPhaseAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);

    auto& apvts = processor.getState();

    // Header Controls
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NPhase::params::kPower, powerBtn);
    addAndMakeVisible(powerBtn);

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

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("accent", "eab354");
    slotABtn.onClick = [this]
    {
        processor.selectSlot(false);
        refreshControlStates();
    };
    addAndMakeVisible(slotABtn);

    copyABBtn.onClick = [this]
    {
        processor.copyActiveToInactive();
        refreshControlStates();
    };
    addAndMakeVisible(copyABBtn);

    slotBBtn.getProperties().set("accent", "4ea8e8");
    slotBBtn.onClick = [this]
    {
        processor.selectSlot(true);
        refreshControlStates();
    };
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this]
    {
        processor.getUndoManager().undo();
        refreshControlStates();
    };
    addAndMakeVisible(undoBtn);

    redoBtn.onClick = [this]
    {
        processor.getUndoManager().redo();
        refreshControlStates();
    };
    addAndMakeVisible(redoBtn);

    calibrateBtn.getProperties().set("accent", "eab354");
    calibrateBtn.getProperties().set("solidOn", true);
    calibrateBtn.setToggleState(true, juce::dontSendNotification);
    calibrateBtn.onClick = [this]
    {
        processor.triggerCalibration();
        refreshControlStates();
    };
    addAndMakeVisible(calibrateBtn);

    lockBtn.getProperties().set("accent", "4ea8e8");
    lockAtt = std::make_unique<ButtonAttachment>(apvts, NPhase::params::kLockCurve, lockBtn);
    addAndMakeVisible(lockBtn);

    phaseFixBtn.getProperties().set("accent", "42c288");
    phaseFixAtt = std::make_unique<ButtonAttachment>(apvts, NPhase::params::kPhaseFix, phaseFixBtn);
    addAndMakeVisible(phaseFixBtn);

    resetBtn.onClick = [this]
    {
        processor.resetMeasurement();
        refreshControlStates();
    };
    addAndMakeVisible(resetBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<PhaseOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: Hosted Plugin Rack
    addPluginBtn.getProperties().set("accent", "eab354");
    addPluginBtn.getProperties().set("solidOn", true);
    addPluginBtn.setToggleState(true, juce::dontSendNotification);
    addPluginBtn.onClick = [this]
    {
        if (pluginPicker)
            pluginPicker->open();
    };
    addAndMakeVisible(addPluginBtn);

    scanBtn.getProperties().set("accent", "42c288");
    scanBtn.onClick = [this]
    {
        auto& cat = processor.getHostChain().getCatalog();
        if (cat.isScanning())
            cat.cancelScan();
        else
            cat.startScan(false);
        refreshControlStates();
    };
    addAndMakeVisible(scanBtn);

    bypassAllBtn.getProperties().set("accent", "f0a038");
    bypassAllBtn.onClick = [this]
    {
        auto& chain = processor.getHostChain();
        const bool anyActive = chain.getActiveSlotCount() > 0;
        chain.setAllBypassed(anyActive);
        processor.notifyChainModified();
        if (rackList) rackList->refreshSlots();
        refreshControlStates();
    };
    addAndMakeVisible(bypassAllBtn);

    clearRackBtn.onClick = [this]
    {
        processor.getHostChain().clearAll();
        processor.resetMeasurement();
        if (rackList) rackList->refreshSlots();
        refreshControlStates();
    };
    addAndMakeVisible(clearRackBtn);

    rackList = std::make_unique<RackListComponent>(processor, [this]
    {
        rackErrorText.clear();
        refreshControlStates();
        repaint();
    });
    rackViewport.setViewedComponent(rackList.get(), false);
    rackViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(rackViewport);

    // Card 2: Transparent Phase Linearizer
    const std::array<const char*, 4> qShort { "1024", "2048", "4096", "8192" };
    for (int i = 0; i < NPhase::params::kQualityCount; ++i)
    {
        auto& b = qualityBtns[static_cast<size_t>(i)];
        b.setButtonText(qShort[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NPhase::params::kQuality, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    for (int i = 0; i < NPhase::params::kChannelModeCount; ++i)
    {
        auto& b = channelModeBtns[static_cast<size_t>(i)];
        b.setButtonText(NPhase::params::kChannelModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "4ea8e8");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NPhase::params::kChannelMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    const std::array<const char*, 5> mShort { "FIXED", "RAW", "DRY", "SUM", "DELTA" };
    for (int i = 0; i < NPhase::params::kMonitorModeCount; ++i)
    {
        auto& b = monitorBtns[static_cast<size_t>(i)];
        b.setButtonText(mShort[static_cast<size_t>(i)]);
        b.getProperties().set("accent", i == 0 ? "42c288" : "f0a038");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NPhase::params::kMonitorMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    autoLearnBtn.getProperties().set("accent", "42c288");
    autoLearnAtt = std::make_unique<ButtonAttachment>(apvts, NPhase::params::kAutoLearn, autoLearnBtn);
    addAndMakeVisible(autoLearnBtn);

    autoPolBtn.getProperties().set("accent", "eab354");
    autoPolAtt = std::make_unique<ButtonAttachment>(apvts, NPhase::params::kAutoPolarity, autoPolBtn);
    addAndMakeVisible(autoPolBtn);

    fixPdcBtn.getProperties().set("accent", "4ea8e8");
    fixPdcAtt = std::make_unique<ButtonAttachment>(apvts, NPhase::params::kFixPdc, fixPdcBtn);
    addAndMakeVisible(fixPdcBtn);

    auto initKnob = [this](juce::Slider& s, const juce::String& accentHex, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        s.onValueChange = [this] { repaint(); };
        addAndMakeVisible(s);
    };

    initKnob(amountSlider,       "eab354", 100.0);
    initKnob(transparencySlider, "42c288",  60.0);
    initKnob(lowLimitSlider,     "e87b4a",  40.0);
    initKnob(highLimitSlider,    "4ea8e8", 20000.0);
    initKnob(mixSlider,          "eab354", 100.0);
    initKnob(trimSlider,         "4ea8e8",   0.0, true);

    amountAtt       = std::make_unique<SliderAttachment>(apvts, NPhase::params::kAmount,       amountSlider);
    transparencyAtt = std::make_unique<SliderAttachment>(apvts, NPhase::params::kTransparency, transparencySlider);
    lowLimitAtt     = std::make_unique<SliderAttachment>(apvts, NPhase::params::kLowLimitHz,   lowLimitSlider);
    highLimitAtt    = std::make_unique<SliderAttachment>(apvts, NPhase::params::kHighLimitHz,  highLimitSlider);
    mixAtt          = std::make_unique<SliderAttachment>(apvts, NPhase::params::kMix,          mixSlider);
    trimAtt         = std::make_unique<SliderAttachment>(apvts, NPhase::params::kTrimDb,       trimSlider);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nPhase";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& pr = NPhase::presets::kFactoryPresets[static_cast<size_t>(i)];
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
            if (rackList) rackList->refreshSlots();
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

    // Plugin Picker Overlay (uses async instantiation for full AUv2 + AUv3 + VST3 stability!)
    pluginPicker = std::make_unique<PluginPickerOverlay>(
        processor.getHostChain().getCatalog(),
        [this](const juce::PluginDescription& desc)
        {
            rackErrorText.clear();
            rackStatusText = "Loading " + desc.name + " [" + (desc.pluginFormatName.containsIgnoreCase("AudioUnit") ? "AU" : "VST3") + "]...";
            repaint();

            juce::Component::SafePointer<NPhaseAudioProcessorEditor> safeThis(this);
            processor.getHostChain().addPluginAsync(
                desc,
                [safeThis, name = desc.name](bool success, const juce::String& err)
                {
                    if (safeThis == nullptr)
                        return;
                    safeThis->rackStatusText.clear();
                    if (success)
                    {
                        safeThis->rackErrorText.clear();
                        if (safeThis->rackList) safeThis->rackList->refreshSlots();
                        // Automatically calibrate the updated chain!
                        safeThis->processor.triggerCalibration();
                    }
                    else
                    {
                        safeThis->rackErrorText = "Load failed (" + name + "): " + err;
                    }
                    safeThis->refreshControlStates();
                    safeThis->repaint();
                });
        },
        [this]
        {
            repaint();
        });
    addChildComponent(*pluginPicker);

    const float savedScale = nbundle::loadSavedUiScale("nPhase", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseW, kBaseH);
    applyUiScale(scaleIndex, false);
    lastCatalogRevision = processor.getHostChain().getCatalog().getCatalogRevision();
    cachedCatalogCount = static_cast<int>(processor.getHostChain().getCatalog().getAvailableEffectPlugins().size());
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NPhaseAudioProcessorEditor::~NPhaseAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NPhaseAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nPhase")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NPhaseAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    if (persist)
        nbundle::saveUiScale("nPhase", s);
}

void NPhaseAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nPhase Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NPhaseAudioProcessorEditor> safeThis(this);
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

void NPhaseAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NPhaseAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();

    const int quality = nbundle::dsp::loadInt(apvts, NPhase::params::kQuality, 1);
    for (int i = 0; i < NPhase::params::kQualityCount; ++i)
        qualityBtns[static_cast<size_t>(i)].setToggleState(i == quality, juce::dontSendNotification);

    const int chMode = nbundle::dsp::loadInt(apvts, NPhase::params::kChannelMode, 0);
    for (int i = 0; i < NPhase::params::kChannelModeCount; ++i)
        channelModeBtns[static_cast<size_t>(i)].setToggleState(i == chMode, juce::dontSendNotification);

    const int monMode = nbundle::dsp::loadInt(apvts, NPhase::params::kMonitorMode, 0);
    for (int i = 0; i < NPhase::params::kMonitorModeCount; ++i)
        monitorBtns[static_cast<size_t>(i)].setToggleState(i == monMode, juce::dontSendNotification);

    if (currentTelemetry.isCalibrating)
        calibrateBtn.setButtonText("CAL " + juce::String(static_cast<int>(currentTelemetry.calibrationProgress * 100.0f)) + "%");
    else if (currentTelemetry.driftDetected)
        calibrateBtn.setButtonText("RE-CAL *");
    else
        calibrateBtn.setButtonText("CALIBRATE");

    auto& cat = processor.getHostChain().getCatalog();
    if (cat.isScanning())
        scanBtn.setButtonText("STOP " + juce::String(static_cast<int>(cat.getScanProgress() * 100.0f)) + "%");
    else
        scanBtn.setButtonText("SCAN");
    scanBtn.setToggleState(cat.isScanning(), juce::dontSendNotification);

    const int nSlots = processor.getHostChain().getSlotCount();
    const int nActive = processor.getHostChain().getActiveSlotCount();
    const bool allBypassed = (nSlots > 0 && nActive == 0);
    bypassAllBtn.setEnabled(nSlots > 0);
    bypassAllBtn.setButtonText(allBypassed ? "ALL ON" : "BYP ALL");
    bypassAllBtn.setToggleState(allBypassed, juce::dontSendNotification);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NPhaseAudioProcessorEditor::timerCallback()
{
    // Safely reclaim retired hosted chain snapshots & FIR kernels off the audio thread
    processor.collectGarbage();

    currentTelemetry = processor.getPhaseEngine().getTelemetry();
    const auto curves = processor.getPhaseEngine().getDisplayCurves();
    if (oledDisplay)
        oledDisplay->updateData(currentTelemetry, curves);

    meterBridge.setLevels(currentTelemetry.inLDb, currentTelemetry.inRDb,
                          currentTelemetry.outLDb, currentTelemetry.outRDb,
                          0.0f, false);

    if (rackList)
        rackList->refreshSlots();

    const uint64_t catRev = processor.getHostChain().getCatalog().getCatalogRevision();
    if (catRev != lastCatalogRevision)
    {
        lastCatalogRevision = catRev;
        cachedCatalogCount = static_cast<int>(processor.getHostChain().getCatalog().getAvailableEffectPlugins().size());
        if (pluginPicker && pluginPicker->isVisible())
            pluginPicker->refreshList();
    }

    refreshControlStates();
    repaint();
}

void NPhaseAudioProcessorEditor::resized()
{
    // Header Bar (y=0..48) — balanced full-width layout with generous preset display
    powerBtn.setBounds(124, 11, 24, 26);
    prevPresetBtn.setBounds(152, 11, 20, 26);
    presetDisplay.setBounds(174, 10, 224, 28);
    nextPresetBtn.setBounds(400, 11, 20, 26);
    savePresetBtn.setBounds(424, 11, 36, 26);

    slotABtn.setBounds(466, 11, 20, 26);
    copyABBtn.setBounds(487, 11, 18, 26);
    slotBBtn.setBounds(506, 11, 20, 26);
    undoBtn.setBounds(532, 11, 36, 26);
    redoBtn.setBounds(570, 11, 36, 26);

    // Flush-right header group (kBaseW = 980, right margin = 12 -> right edge = 968)
    calibrateBtn.setBounds(618, 11, 96, 26);
    lockBtn.setBounds(718, 11, 56, 26);
    phaseFixBtn.setBounds(778, 11, 84, 26);
    resetBtn.setBounds(866, 11, 52, 26);
    scaleBtn.setBounds(922, 11, 46, 26);

    // Upper Deck — Enlarged Calibration & Phase OLED (+30% taller: 274 px!) (y=56..330)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 870, 274);
    meterBridge.setBounds(890, 56, 78, 274);

    // Card 1: Hosted Plugin Rack (x=12..486, y=340..648)
    addPluginBtn.setBounds(24, 370, 104, 24);
    scanBtn.setBounds(132, 370, 58, 24);
    bypassAllBtn.setBounds(194, 370, 62, 24);
    clearRackBtn.setBounds(260, 370, 50, 24);

    rackViewport.setBounds(24, 402, 450, 200);
    if (rackList)
        rackList->setSize(rackViewport.getWidth() - 10, std::max(200, rackList->getHeight()));

    // Card 2: Transparent Phase Linearizer (x=496..968, y=340..648)
    // Row 1: Quality (4 btns) + Channel Mode (3 btns)
    for (int i = 0; i < 4; ++i)
        qualityBtns[static_cast<size_t>(i)].setBounds(508 + i * 50, 370, 46, 24);
    for (int i = 0; i < 3; ++i)
        channelModeBtns[static_cast<size_t>(i)].setBounds(720 + i * 80, 370, 76, 24);

    // Row 2: Monitor (5 btns) + AutoLearn + AutoPol + FixPdc
    for (int i = 0; i < 5; ++i)
        monitorBtns[static_cast<size_t>(i)].setBounds(508 + i * 50, 400, 48, 24);
    autoLearnBtn.setBounds(762, 400, 62, 24);
    autoPolBtn.setBounds(828, 400, 56, 24);
    fixPdcBtn.setBounds(888, 400, 68, 24);

    // Row 3: 6 Rotary Knobs
    auto placeKnob = [](juce::Slider& s, int cx, int y, int size = 56)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };
    placeKnob(amountSlider,       542, 460, 56);
    placeKnob(transparencySlider, 618, 460, 56);
    placeKnob(lowLimitSlider,     694, 460, 56);
    placeKnob(highLimitSlider,    770, 460, 56);
    placeKnob(mixSlider,          846, 460, 56);
    placeKnob(trimSlider,         922, 460, 56);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
    if (pluginPicker)
        pluginPicker->setBounds(0, 0, kBaseW, kBaseH);
}

void NPhaseAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 12, 4, 108, 40 }, "nPhase", "PHASE RACK");

    // Cards (y=340..648, height=308)
    nbundle::drawCard(g, { 12,  340, 474, 308 }, "HOSTED PLUGIN RACK (AU / VST3)",   kGold);
    nbundle::drawCard(g, { 496, 340, 472, 308 }, "TRANSPARENT PHASE LINEARIZER",     kEmerald);

    // Rack counter & latency summary (top right of Card 1)
    {
        const int nFx = processor.getHostChain().getSlotCount();
        const int nAct = processor.getHostChain().getActiveSlotCount();
        const juce::String rackSummary = juce::String(nAct) + "/" + juce::String(nFx) + " ON  |  "
            + juce::String(currentTelemetry.chainLatencySamples) + " smp";
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(rackSummary, 316, 370, 158, 24, juce::Justification::centredRight);
    }

    // Card 1 Bottom Status Well
    {
        const juce::Rectangle<int> infoBox(24, 608, 450, 28);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(infoBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(infoBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        auto& cat = processor.getHostChain().getCatalog();
        juce::String msg;
        juce::Colour col = kTextMuted;
        if (rackErrorText.isNotEmpty())
        {
            msg = rackErrorText;
            col = kRedAlert;
        }
        else if (rackStatusText.isNotEmpty())
        {
            msg = rackStatusText;
            col = kGold;
        }
        else if (cat.isScanning())
        {
            msg = cat.getScanStatusText();
            col = kEmerald;
        }
        else if (currentTelemetry.polarityInverted)
        {
            const bool autoPol = nbundle::dsp::loadBool(processor.getState(), NPhase::params::kAutoPolarity, true);
            msg = autoPol
                ? juce::String::fromUTF8("CHAIN POLARITY 180\xc2\xb0 DETECTED \xe2\x80\x94 AUTO-CORRECTED")
                : juce::String::fromUTF8("CHAIN POLARITY 180\xc2\xb0 DETECTED (ENABLE AUTO POL)");
            col = autoPol ? kEmerald : kAmber;
        }
        else
        {
            msg = "CATALOG: " + juce::String(cachedCatalogCount) + " AU/VST3 FX   |   ON/OFF TOGGLES SLOT, UI OPENS BESIDE";
        }

        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(col);
        g.drawFittedText(msg, infoBox.reduced(10, 2), juce::Justification::centredLeft, 1, 0.85f);
    }

    // Card 2 Knob Readouts
    nbundle::drawKnobReadout(g, amountSlider,       "AMOUNT",     nbundle::fmtPct(amountSlider.getValue()));
    nbundle::drawKnobReadout(g, transparencySlider, "GUARD",      nbundle::fmtPct(transparencySlider.getValue()));
    nbundle::drawKnobReadout(g, lowLimitSlider,     "LOW LIM",    nbundle::fmtFreq(lowLimitSlider.getValue()));
    nbundle::drawKnobReadout(g, highLimitSlider,    "HIGH LIM",   nbundle::fmtFreq(highLimitSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,          "MIX",        nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, trimSlider,         "TRIM",       nbundle::fmtDb(trimSlider.getValue()));

    // Card 2 Bottom Telemetry Well
    {
        const juce::Rectangle<int> stBox(508, 566, 448, 70);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(stBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(stBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        const bool fixPdc = nbundle::dsp::loadBool(processor.getState(), NPhase::params::kFixPdc, true);
        const int extraLat = fixPdc ? std::max(0, currentTelemetry.detectedExtraLatency) : 0;
        const int totalLat = currentTelemetry.chainLatencySamples + extraLat + currentTelemetry.firLatencySamples;
        const double latMs = (static_cast<double>(totalLat) / std::max(8000.0, currentTelemetry.sampleRate)) * 1000.0;
        const int monMode = nbundle::dsp::loadInt(processor.getState(), NPhase::params::kMonitorMode, 0);

        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(monMode == 0 ? kEmerald : kAmber);
        const juce::String line1 = (monMode == 0)
            ? ("UNITY-MAGNITUDE ALL-PASS FIR   |   EQ RIPPLE: +/-" + juce::String(currentTelemetry.firMagRippleDb, 2) + " dB")
            : ("AUDITIONING: " + juce::String(NPhase::params::kMonitorModeNames[static_cast<size_t>(std::clamp(monMode, 0, 4))]) + " (PDC MATCHED)");
        g.drawText(line1, stBox.getX() + 10, stBox.getY() + 8, stBox.getWidth() - 20, 15, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(9.5f)));
        g.setColour(kTextMain);
        const juce::String extraStr = (currentTelemetry.detectedExtraLatency > 0)
            ? (" + " + juce::String(currentTelemetry.detectedExtraLatency) + (fixPdc ? " FIXED" : " UNRPT"))
            : "";
        const juce::String line2 = "FIR: " + juce::String(currentTelemetry.firLatencySamples * 2) + " taps ("
            + juce::String(currentTelemetry.firLatencySamples) + " smp)" + extraStr + "  |  PDC: "
            + juce::String(totalLat) + " smp (" + juce::String(latMs, 1) + " ms)";
        g.drawText(line2, stBox.getX() + 10, stBox.getY() + 26, stBox.getWidth() - 20, 15, juce::Justification::centredLeft);

        g.setColour(kTextMuted);
        const juce::String line3 = currentTelemetry.hasMeasurement
            ? ("TRANSIENT FOCUS: " + juce::String(currentTelemetry.crestGainDb >= 0.0f ? "+" : "")
               + juce::String(currentTelemetry.crestGainDb, 2) + " dB   |   PRE-RING GUARD: "
               + nbundle::fmtPct(transparencySlider.getValue()))
            : "PRE-RING GUARD LIMITS ANTI-CAUSAL ENERGY BELOW AUDITORY PRE-MASKING THRESHOLD";
        g.drawText(line3, stBox.getX() + 10, stBox.getY() + 44, stBox.getWidth() - 20, 15, juce::Justification::centredLeft);
    }
}

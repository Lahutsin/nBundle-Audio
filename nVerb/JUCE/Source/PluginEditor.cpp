#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1080;
constexpr int kBaseHeight = 560;
constexpr std::array<float, 4> kScaleFactors { 0.75f, 1.0f, 1.25f, 1.50f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

void setParamNormalized(juce::AudioProcessorValueTreeState& state, const juce::String& id, float plainVal)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(plainVal));
}

float getParamPlain(juce::AudioProcessorValueTreeState& state, const char* id, float defVal = 0.0f)
{
    return nbundle::dsp::loadFloat(state, id, defVal);
}
} // namespace

// ============================================================================
// VerbOledDisplay: Live Decay Envelope + Tail EQ/Damping Curve + Ducking GR
// ============================================================================
VerbOledDisplay::VerbOledDisplay(NVerbAudioProcessor& proc)
    : processor(proc)
{
    tailHistory.fill(-72.0f);
    duckHistory.fill(0.0f);
}

void VerbOledDisplay::updateData(const NVerb::MeterSnapshot& meters)
{
    latestMeters = meters;
    processor.getDsp().copyHistory(tailHistory, duckHistory);
    repaint();
}

juce::Rectangle<float> VerbOledDisplay::getPlotArea() const noexcept
{
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    return bounds.reduced(14.0f, 26.0f).withTrimmedBottom(4.0f);
}

float VerbOledDisplay::freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept
{
    constexpr float fMin = 20.0f;
    constexpr float fMax = 20000.0f;
    const float clamped = juce::jlimit(fMin, fMax, freqHz);
    const float norm = std::log10(clamped / fMin) / std::log10(fMax / fMin);
    return plot.getX() + norm * plot.getWidth();
}

float VerbOledDisplay::xToFreq(float x, juce::Rectangle<float> plot) const noexcept
{
    const float norm = juce::jlimit(0.0f, 1.0f, (x - plot.getX()) / std::max(1.0f, plot.getWidth()));
    return 20.0f * std::pow(1000.0f, norm);
}

float VerbOledDisplay::dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept
{
    const float norm = juce::jlimit(0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
    return plot.getBottom() - norm * plot.getHeight();
}

void VerbOledDisplay::ensureResponseModelCurrent() const noexcept
{
    auto& state = processor.getState();
    const float dampHz      = getParamPlain(state, NVerb::params::dampFreq, 6800.0f);
    const float hpfHz       = getParamPlain(state, NVerb::params::hpfFreq, 85.0f);
    const float lpfHz       = getParamPlain(state, NVerb::params::lpfFreq, 12500.0f);
    const float lowShelfDb  = getParamPlain(state, NVerb::params::lowShelfDb, 0.0f);
    const float highShelfDb = getParamPlain(state, NVerb::params::highShelfDb, 0.0f);
    const float sr          = static_cast<float>(processor.getActiveSampleRate());

    if (std::abs(hpfHz - cachedHpfHz) > 0.05f
        || std::abs(lpfHz - cachedLpfHz) > 0.05f
        || std::abs(lowShelfDb - cachedLowShelfDb) > 0.01f
        || std::abs(highShelfDb - cachedHighShelfDb) > 0.01f
        || std::abs(dampHz - cachedDampHz) > 0.05f
        || std::abs(sr - cachedSr) > 1.0f)
    {
        cachedResponseModel.configure(hpfHz, lpfHz, lowShelfDb, highShelfDb, dampHz, sr);
        cachedHpfHz = hpfHz;
        cachedLpfHz = lpfHz;
        cachedLowShelfDb = lowShelfDb;
        cachedHighShelfDb = highShelfDb;
        cachedDampHz = dampHz;
        cachedSr = sr;
    }
}

juce::Point<float> VerbOledDisplay::getHandlePosition(EqHandle handle, juce::Rectangle<float> plot) const noexcept
{
    ensureResponseModelCurrent();
    float fHz = 1000.0f;
    switch (handle)
    {
        case kHandleHpf:       fHz = cachedHpfHz; break;
        case kHandleLowShelf:  fHz = static_cast<float>(NVerb::Processor::kLowShelfHz); break;
        case kHandleHighShelf: fHz = static_cast<float>(NVerb::Processor::kHighShelfHz); break;
        case kHandleLpf:       fHz = cachedLpfHz; break;
        default: break;
    }

    const float respDb = cachedResponseModel.evaluateDb(fHz);
    return { freqToX(fHz, plot), dbToY(respDb, plot, kEqMinDb, kEqMaxDb) };
}

VerbOledDisplay::EqHandle VerbOledDisplay::hitTestHandle(juce::Point<float> pos, juce::Rectangle<float> plot) const noexcept
{
    constexpr std::array<EqHandle, 4> kHandles {
        kHandleHpf, kHandleLowShelf, kHandleHighShelf, kHandleLpf
    };

    EqHandle best = kHandleNone;
    float bestDist = 16.0f;
    for (EqHandle h : kHandles)
    {
        const float d = pos.getDistanceFrom(getHandlePosition(h, plot));
        if (d < bestDist)
        {
            bestDist = d;
            best = h;
        }
    }
    return best;
}

const char* VerbOledDisplay::getParamIdForHandle(EqHandle handle) const noexcept
{
    switch (handle)
    {
        case kHandleHpf:       return NVerb::params::hpfFreq;
        case kHandleLowShelf:  return NVerb::params::lowShelfDb;
        case kHandleHighShelf: return NVerb::params::highShelfDb;
        case kHandleLpf:       return NVerb::params::lpfFreq;
        default:               return nullptr;
    }
}

void VerbOledDisplay::updateCursorForHandle(EqHandle handle)
{
    switch (handle)
    {
        case kHandleHpf:
        case kHandleLpf:
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            break;
        case kHandleLowShelf:
        case kHandleHighShelf:
            setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
            break;
        default:
            setMouseCursor(juce::MouseCursor::NormalCursor);
            break;
    }
}

void VerbOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    const EqHandle nextHover = plot.expanded(14.0f).contains(e.position)
                                   ? hitTestHandle(e.position, plot)
                                   : kHandleNone;
    if (nextHover != hoverHandle)
    {
        hoverHandle = nextHover;
        updateCursorForHandle(hoverHandle);
        repaint();
    }
}

void VerbOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (activeHandle == kHandleNone && hoverHandle != kHandleNone)
    {
        hoverHandle = kHandleNone;
        updateCursorForHandle(kHandleNone);
        repaint();
    }
}

void VerbOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    if (!plot.expanded(14.0f).contains(e.position))
        return;

    const EqHandle hit = hitTestHandle(e.position, plot);
    if (hit == kHandleNone)
        return;

    const char* paramId = getParamIdForHandle(hit);
    if (paramId == nullptr)
        return;

    auto* param = processor.getState().getParameter(paramId);
    if (param == nullptr)
        return;

    activeHandle = hit;
    hoverHandle = hit;
    activeParam = param;
    dragStartY = e.position.y;
    dragStartPlain = getParamPlain(processor.getState(), paramId, 0.0f);
    activeParam->beginChangeGesture();
    updateCursorForHandle(activeHandle);
    repaint();
}

void VerbOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (activeHandle == kHandleNone || activeParam == nullptr)
        return;

    const auto plot = getPlotArea();
    float newVal = dragStartPlain;

    if (activeHandle == kHandleHpf)
    {
        newVal = juce::jlimit(20.0f, 800.0f, xToFreq(e.position.x, plot));
    }
    else if (activeHandle == kHandleLpf)
    {
        newVal = juce::jlimit(1000.0f, 20000.0f, xToFreq(e.position.x, plot));
    }
    else if (activeHandle == kHandleLowShelf || activeHandle == kHandleHighShelf)
    {
        const float dbPerPx = (kEqMaxDb - kEqMinDb) / std::max(1.0f, plot.getHeight());
        newVal = juce::jlimit(-12.0f, 12.0f, dragStartPlain + (dragStartY - e.position.y) * dbPerPx * 1.35f);
    }

    activeParam->setValueNotifyingHost(activeParam->convertTo0to1(newVal));
    repaint();
}

void VerbOledDisplay::mouseUp(const juce::MouseEvent& e)
{
    if (activeParam != nullptr)
    {
        activeParam->endChangeGesture();
        activeParam = nullptr;
    }
    activeHandle = kHandleNone;

    const auto plot = getPlotArea();
    hoverHandle = plot.expanded(14.0f).contains(e.position)
                      ? hitTestHandle(e.position, plot)
                      : kHandleNone;
    updateCursorForHandle(hoverHandle);
    repaint();
}

void VerbOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    const EqHandle hit = hitTestHandle(e.position, plot);
    const char* paramId = getParamIdForHandle(hit);
    if (paramId == nullptr)
        return;

    if (auto* param = processor.getState().getParameter(paramId))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->getDefaultValue());
        param->endChangeGesture();
        repaint();
    }
}

void VerbOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);

    // Recessed OLED well
    drawOledFrame(g, bounds, kGold, 7.0f);

    ensureResponseModelCurrent();
    auto& state = processor.getState();
    const int   modeIdx     = juce::jlimit(0, NVerb::params::kModeCount - 1,
                                           static_cast<int>(std::lround(getParamPlain(state, NVerb::params::mode, 1.0f))));
    const float decaySec    = getParamPlain(state, NVerb::params::decay, 2.4f);
    const float preDelay    = getParamPlain(state, NVerb::params::preDelay, 22.0f);
    const bool  preSync     = getParamPlain(state, NVerb::params::preDelaySync, 0.0f) >= 0.5f;
    const float dampHz      = cachedDampHz;
    const float hpfHz       = cachedHpfHz;
    const float lpfHz       = cachedLpfHz;
    const float lowShelfDb  = cachedLowShelfDb;
    const float highShelfDb = cachedHighShelfDb;
    const bool  isFrozen    = getParamPlain(state, NVerb::params::freeze, 0.0f) >= 0.5f;

    const auto plot = getPlotArea();

    // Subtle grid: frequency verticals & dB horizontals
    constexpr std::array<float, 6> kGridFreqs { 50.0f, 100.0f, 250.0f, 1000.0f, 4000.0f, 12000.0f };
    constexpr std::array<const char*, 6> kGridLabels { "50", "100", "250", "1k", "4k", "12k" };
    g.setFont(juce::Font(juce::FontOptions(8.5f)));
    for (size_t i = 0; i < kGridFreqs.size(); ++i)
    {
        const float gx = freqToX(kGridFreqs[i], plot);
        g.setColour(kCardBorder.withAlpha(0.50f));
        g.drawVerticalLine(juce::roundToInt(gx), plot.getY(), plot.getBottom());
        g.setColour(kTextDim);
        g.drawText(kGridLabels[i], juce::roundToInt(gx) - 14, juce::roundToInt(plot.getBottom()) + 3,
                   28, 12, juce::Justification::centred);
    }

    constexpr std::array<float, 4> kGridDbs { -6.0f, -18.0f, -36.0f, -54.0f };
    for (float db : kGridDbs)
    {
        const float gy = dbToY(db, plot, -66.0f, 0.0f);
        g.setColour(kCardBorder.withAlpha(0.45f));
        g.drawHorizontalLine(juce::roundToInt(gy), plot.getX(), plot.getRight());
    }

    // 1. Live Reverb Tail Decay Envelope (scrolling history)
    {
        juce::Path envFill;
        juce::Path envLine;
        const int n = NVerb::Processor::kHistorySize;
        for (int i = 0; i < n; ++i)
        {
            const float x = plot.getX() + (static_cast<float>(i) / static_cast<float>(n - 1)) * plot.getWidth();
            const float y = dbToY(tailHistory[static_cast<size_t>(i)], plot, -66.0f, 0.0f);
            if (i == 0)
            {
                envLine.startNewSubPath(x, y);
                envFill.startNewSubPath(x, plot.getBottom());
                envFill.lineTo(x, y);
            }
            else
            {
                envLine.lineTo(x, y);
                envFill.lineTo(x, y);
            }
        }
        envFill.lineTo(plot.getRight(), plot.getBottom());
        envFill.closeSubPath();

        juce::Colour tailCol = kGold;
        if (isFrozen)
            tailCol = kCyan;
        else if (modeIdx == NVerb::params::kShimmer)
            tailCol = kModAccent;
        else if (modeIdx == NVerb::params::kNonlin)
            tailCol = kCoral;
        else if (modeIdx == NVerb::params::kSpring)
            tailCol = kEmerald;
        else if (modeIdx == NVerb::params::kBlackhole)
            tailCol = kCyan;
        g.setGradientFill(juce::ColourGradient(tailCol.withAlpha(0.32f), plot.getX(), plot.getY(),
                                               tailCol.withAlpha(0.02f), plot.getX(), plot.getBottom(), false));
        g.fillPath(envFill);
        g.setColour(tailCol.withAlpha(0.88f));
        g.strokePath(envLine, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 2. Live Ducking Gain Reduction Trace (downward from top in warm Amber)
    {
        bool anyDuck = false;
        for (float d : duckHistory)
            if (d > 0.15f) { anyDuck = true; break; }

        if (anyDuck)
        {
            juce::Path duckFill;
            juce::Path duckLine;
            const int n = NVerb::Processor::kHistorySize;
            for (int i = 0; i < n; ++i)
            {
                const float x = plot.getX() + (static_cast<float>(i) / static_cast<float>(n - 1)) * plot.getWidth();
                const float gr = juce::jlimit(0.0f, 24.0f, duckHistory[static_cast<size_t>(i)]);
                const float y = plot.getY() + (gr / 24.0f) * (plot.getHeight() * 0.55f);
                if (i == 0)
                {
                    duckLine.startNewSubPath(x, y);
                    duckFill.startNewSubPath(x, plot.getY());
                    duckFill.lineTo(x, y);
                }
                else
                {
                    duckLine.lineTo(x, y);
                    duckFill.lineTo(x, y);
                }
            }
            duckFill.lineTo(plot.getRight(), plot.getY());
            duckFill.closeSubPath();

            g.setColour(kAmber.withAlpha(0.18f));
            g.fillPath(duckFill);
            g.setColour(kAmber.withAlpha(0.85f));
            g.strokePath(duckLine, juce::PathStrokeType(1.4f));
        }
    }

    // 3. Analytical Tail EQ (HPF + LPF + Low/High Shelf) + Damping Response Curve (Sapphire/Sky overlay)
    {
        constexpr float eqMinDb = kEqMinDb;
        constexpr float eqMaxDb = kEqMaxDb;

        // Subtle 0 dB reference line for Tail EQ
        const float yZero = dbToY(0.0f, plot, eqMinDb, eqMaxDb);
        g.setColour(kTextDim.withAlpha(0.28f));
        g.drawHorizontalLine(juce::roundToInt(yZero), plot.getX(), plot.getRight());

        juce::Path eqPath;
        constexpr int kSteps = 128;
        for (int i = 0; i <= kSteps; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(kSteps);
            const float freq = 20.0f * std::pow(1000.0f, norm); // 20 Hz .. 20 kHz
            const float respDb = cachedResponseModel.evaluateDb(freq);
            const float x = plot.getX() + norm * plot.getWidth();
            const float y = dbToY(respDb, plot, eqMinDb, eqMaxDb);
            if (i == 0) eqPath.startNewSubPath(x, y);
            else        eqPath.lineTo(x, y);
        }
        drawGlowingPath(g, eqPath, kSky.withAlpha(0.94f), 1.9f, 0.22f);

        // Passive damping contour reference marker
        {
            const float mx = freqToX(dampHz, plot);
            const float respDb = cachedResponseModel.evaluateDb(dampHz);
            const float my = dbToY(respDb, plot, eqMinDb, eqMaxDb);
            g.setColour(kCoral.withAlpha(0.35f));
            const float dash[2] = { 3.0f, 3.0f };
            g.drawDashedLine(juce::Line<float>(mx, plot.getY(), mx, plot.getBottom()), dash, 2, 1.0f);
            g.setColour(kCoral.withAlpha(0.85f));
            g.fillEllipse(mx - 2.8f, my - 2.8f, 5.6f, 5.6f);
            g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
            g.drawText("DAMP", juce::roundToInt(mx) - 20, juce::roundToInt(plot.getY()) + 2, 40, 11, juce::Justification::centred);
        }

        // Interactive draggable Tail EQ nodes (HPF, Low Shelf, High Shelf, LPF)
        auto drawEqNode = [&](EqHandle handle, float fHz, juce::Colour col, const juce::String& tag, const juce::String& valText, bool drawVerticalGuide)
        {
            const float mx = freqToX(fHz, plot);
            const float respDb = cachedResponseModel.evaluateDb(fHz);
            const float my = dbToY(respDb, plot, eqMinDb, eqMaxDb);

            const bool isActive = (activeHandle == handle);
            const bool isHover  = (hoverHandle == handle) || isActive;

            if (drawVerticalGuide)
            {
                g.setColour(col.withAlpha(isHover ? 0.65f : 0.40f));
                const float dash[2] = { 3.0f, 3.0f };
                g.drawDashedLine(juce::Line<float>(mx, plot.getY(), mx, plot.getBottom()), dash, 2, 1.0f);
            }
            else if (isHover)
            {
                g.setColour(col.withAlpha(0.35f));
                g.drawVerticalLine(juce::roundToInt(mx), plot.getY(), plot.getBottom());
            }

            if (isHover)
            {
                g.setColour(col.withAlpha(isActive ? 0.34f : 0.22f));
                g.fillEllipse(mx - 10.0f, my - 10.0f, 20.0f, 20.0f);
            }

            const float r = isHover ? 5.2f : 4.2f;
            g.setColour(kSurfaceWell);
            g.fillEllipse(mx - r - 1.2f, my - r - 1.2f, (r + 1.2f) * 2.0f, (r + 1.2f) * 2.0f);
            g.setColour(isActive ? col.brighter(0.25f) : col);
            g.fillEllipse(mx - r, my - r, r * 2.0f, r * 2.0f);
            if (isHover)
            {
                g.setColour(kTextMain.withAlpha(0.90f));
                g.drawEllipse(mx - r - 1.0f, my - r - 1.0f, (r + 1.0f) * 2.0f, (r + 1.0f) * 2.0f, 1.1f);
            }

            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.setColour(isHover ? col.brighter(0.2f) : col.withAlpha(0.90f));
            if (drawVerticalGuide)
                g.drawText(tag, juce::roundToInt(mx) - 22, juce::roundToInt(plot.getY()) + 2, 44, 11, juce::Justification::centred);
            else
                g.drawText(tag, juce::roundToInt(mx) - 18, juce::roundToInt(my) - 18, 36, 11, juce::Justification::centred);

            if (isHover)
            {
                const juce::String tip = tag + " " + valText;
                const float tipW = 68.0f;
                const float tipH = 15.0f;
                const float tipX = juce::jlimit(plot.getX() + 2.0f, plot.getRight() - tipW - 2.0f, mx - tipW * 0.5f);
                const float tipY = (my > plot.getY() + 26.0f) ? (my - 24.0f) : (my + 12.0f);
                const juce::Rectangle<float> pill(tipX, tipY, tipW, tipH);
                g.setColour(kBgObsidian.withAlpha(0.92f));
                g.fillRoundedRectangle(pill, 3.5f);
                g.setColour(col.withAlpha(0.85f));
                g.drawRoundedRectangle(pill, 3.5f, 1.0f);
                g.setColour(kTextMain);
                g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
                g.drawText(tip, pill.toNearestInt(), juce::Justification::centred);
            }
        };

        drawEqNode(kHandleHpf,       hpfHz,                                          kSky,   "HPF", nbundle::fmtFreq(hpfHz), true);
        drawEqNode(kHandleLowShelf,  static_cast<float>(NVerb::Processor::kLowShelfHz),  kCoral, "LS",  nbundle::fmtDb(lowShelfDb, true), false);
        drawEqNode(kHandleHighShelf, static_cast<float>(NVerb::Processor::kHighShelfHz), kCyan,  "HS",  nbundle::fmtDb(highShelfDb, true), false);
        drawEqNode(kHandleLpf,       lpfHz,                                          kGold,  "LPF", nbundle::fmtFreq(lpfHz), true);
    }

    // Header telemetry bar inside OLED
    const auto headerArea = bounds.reduced(12.0f, 6.0f).removeFromTop(16.0f);
    g.setFont(makeMonoFont(9.5f, true));
    g.setColour(kGold);
    const juce::String modeStr = NVerb::params::kModeNames[static_cast<size_t>(modeIdx)];
    const juce::String pdStr = preSync
        ? juce::String(NVerb::params::preDelaySyncLabel(preDelay))
        : (juce::String(static_cast<int>(std::round(preDelay))) + " ms");

    const juce::String leftInfo = modeStr + "   |   RT60 " + juce::String(decaySec, decaySec < 10.0f ? 2 : 1) + " s   |   PRE " + pdStr;
    g.drawText(leftInfo, headerArea.toNearestInt(), juce::Justification::centredLeft);

    // Right status badges (FREEZE / DUCK GR / TAIL)
    juce::String rightInfo;
    if (isFrozen)
        rightInfo = "FROZEN SUSTAIN";
    else if (latestMeters.duckGrDb > 0.2f)
        rightInfo = "DUCK -" + juce::String(latestMeters.duckGrDb, 1) + " dB";
    else
        rightInfo = "TAIL " + juce::String(static_cast<int>(std::round(latestMeters.tailEnergyDb))) + " dBFS";

    g.setColour(isFrozen ? kCyan : (latestMeters.duckGrDb > 0.2f ? kAmber : kTextMuted));
    g.drawText(rightInfo, headerArea.toNearestInt(), juce::Justification::centredRight);
}

// ============================================================================
// VerbMeterBridge: Stereo IN/OUT + Ducking GR
// ============================================================================
void VerbMeterBridge::setMeters(const NVerb::MeterSnapshot& m)
{
    snap = m;
    auto holdPeak = [](float& held, float cur) {
        held = (cur > held) ? cur : (held - 0.35f);
        if (held < -72.0f) held = -72.0f;
    };
    holdPeak(peakInL,  m.inPeakL);
    holdPeak(peakInR,  m.inPeakR);
    holdPeak(peakOutL, m.outPeakL);
    holdPeak(peakOutR, m.outPeakR);
    repaint();
}

void VerbMeterBridge::drawLevelBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb)
{
    using namespace nbundle::theme;
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(r, 2.5f);

    const float norm = juce::jlimit(0.0f, 1.0f, (levelDb + 60.0f) / 60.0f);
    if (norm > 0.005f)
    {
        const float h = r.getHeight() * norm;
        const auto fill = r.withTop(r.getBottom() - h);
        juce::ColourGradient grad(kEmerald, r.getX(), r.getBottom(),
                                  kRedAlert, r.getX(), r.getY(), false);
        grad.addColour(0.72, kGold);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(fill, 2.0f);
    }

    const float pNorm = juce::jlimit(0.0f, 1.0f, (peakDb + 60.0f) / 60.0f);
    if (pNorm > 0.02f)
    {
        const float py = r.getBottom() - r.getHeight() * pNorm;
        g.setColour(peakDb > -0.5f ? kRedAlert : kTextMain.withAlpha(0.85f));
        g.fillRect(r.getX(), py, r.getWidth(), 1.8f);
    }
}

void VerbMeterBridge::drawGrBar(juce::Graphics& g, juce::Rectangle<float> r, float grDb, float maxGrDb)
{
    using namespace nbundle::theme;
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(r, 2.5f);

    const float norm = juce::jlimit(0.0f, 1.0f, grDb / maxGrDb);
    if (norm > 0.005f)
    {
        const float h = r.getHeight() * norm;
        g.setColour(kAmber);
        g.fillRoundedRectangle(r.withHeight(h), 2.0f);
    }
}

void VerbMeterBridge::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    auto area = getLocalBounds().reduced(8, 6);
    const auto labelRow = area.removeFromBottom(14);
    const auto bars = area.toFloat();

    const float barW = 11.0f;
    const float pairGap = 3.0f;
    const float groupGap = 10.0f;
    const float totalW = barW * 5.0f + pairGap * 2.0f + groupGap * 2.0f;
    float x = bars.getCentreX() - totalW * 0.5f;

    drawLevelBar(g, { x, bars.getY(), barW, bars.getHeight() }, snap.inPeakL, peakInL);
    x += barW + pairGap;
    drawLevelBar(g, { x, bars.getY(), barW, bars.getHeight() }, snap.inPeakR, peakInR);
    const float inCenterX = x - pairGap * 0.5f;

    x += barW + groupGap;
    drawGrBar(g, { x, bars.getY(), barW, bars.getHeight() }, snap.duckGrDb, 20.0f);
    const float grCenterX = x + barW * 0.5f;

    x += barW + groupGap;
    drawLevelBar(g, { x, bars.getY(), barW, bars.getHeight() }, snap.outPeakL, peakOutL);
    x += barW + pairGap;
    drawLevelBar(g, { x, bars.getY(), barW, bars.getHeight() }, snap.outPeakR, peakOutR);
    const float outCenterX = x - pairGap * 0.5f;

    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("IN",   juce::roundToInt(inCenterX)  - 14, labelRow.getY(), 28, 13, juce::Justification::centred);
    g.setColour(snap.duckGrDb > 0.2f ? kAmber : kTextMuted);
    g.drawText("DUCK", juce::roundToInt(grCenterX)  - 16, labelRow.getY(), 32, 13, juce::Justification::centred);
    g.setColour(kTextMuted);
    g.drawText("OUT",  juce::roundToInt(outCenterX) - 14, labelRow.getY(), 28, 13, juce::Justification::centred);
}

// ============================================================================
// NVerbAudioProcessorEditor
// ============================================================================
NVerbAudioProcessorEditor::NVerbAudioProcessorEditor(NVerbAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);

    auto attachSlider = [this](juce::Slider& s, const char* paramId, const juce::String& accentHex,
                               bool bipolar, double defVal)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        addAndMakeVisible(s);
        sliderAttachments.push_back(std::make_unique<SliderAttachment>(processor.getState(), paramId, s));
    };

    auto attachToggle = [this](juce::ToggleButton& b, const char* paramId, const juce::String& accentHex, bool solidOn)
    {
        b.getProperties().set("accent", accentHex);
        b.getProperties().set("solidOn", solidOn);
        addAndMakeVisible(b);
        buttonAttachments.push_back(std::make_unique<ButtonAttachment>(processor.getState(), paramId, b));
    };

    // Header bar controls
    powerBtn.getProperties().set("powerIcon", true);
    attachToggle(powerBtn, NVerb::params::power, "eab354", true);

    for (auto* b : { &prevPresetBtn, &nextPresetBtn, &savePresetBtn, &slotABtn, &copyABBtn, &slotBBtn, &undoBtn, &redoBtn, &scaleBtn })
        addAndMakeVisible(*b);

    addAndMakeVisible(presetDisplay);
    presetDisplay.onClick = [this] {
        if (presetBrowser)
            presetBrowser->open();
    };

    prevPresetBtn.onClick = [this] {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            currentUserPresetPath.clear();
            processor.setCurrentProgram((processor.getCurrentProgram() - 1 + n) % n);
            updatePresetDisplay();
        }
    };
    nextPresetBtn.onClick = [this] {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            currentUserPresetPath.clear();
            processor.setCurrentProgram((processor.getCurrentProgram() + 1) % n);
            updatePresetDisplay();
        }
    };
    savePresetBtn.onClick = [this] { savePresetDialog(); };

    slotABtn.onClick  = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick  = [this] { processor.selectSlot(true);  refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    undoBtn.onClick   = [this] { processor.getUndoManager().undo(); };
    redoBtn.onClick   = [this] { processor.getUndoManager().redo(); };

    attachToggle(freezeBtn,  NVerb::params::freeze,  "42b8d4", true);
    attachToggle(mixLockBtn, NVerb::params::mixLock, "42c288", false);
    attachToggle(killDryBtn, NVerb::params::killDry, "e87b4a", false);
    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };

    // Middle Row: Mode Selector + OLED + Meter Bridge
    for (int i = 0; i < NVerb::params::kModeCount; ++i)
    {
        modeBtns[static_cast<size_t>(i)].setButtonText(NVerb::params::kModeNames[static_cast<size_t>(i)]);
        const char* modeAccent = "eab354";
        if (i == NVerb::params::kShimmer)        modeAccent = "c78cff";
        else if (i == NVerb::params::kNonlin)    modeAccent = "e87b4a";
        else if (i == NVerb::params::kSpring)    modeAccent = "42c288";
        else if (i == NVerb::params::kBlackhole) modeAccent = "42b8d4";
        modeBtns[static_cast<size_t>(i)].getProperties().set("accent", modeAccent);
        modeBtns[static_cast<size_t>(i)].onClick = [this, i] {
            setParamNormalized(processor.getState(), NVerb::params::mode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(modeBtns[static_cast<size_t>(i)]);
    }

    oledDisplay = std::make_unique<VerbOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Bottom Row: Main Space
    attachSlider(decaySlider,     NVerb::params::decay,        "eab354", false, 2.4);
    attachSlider(preDelaySlider,  NVerb::params::preDelay,     "4ea8e8", false, 22.0);
    attachToggle(preDelaySyncBtn, NVerb::params::preDelaySync, "4ea8e8", false);
    attachSlider(sizeSlider,      NVerb::params::size,         "eab354", false, 100.0);
    attachSlider(diffusionSlider, NVerb::params::diffusion,    "42c288", false, 78.0);
    attachSlider(dampFreqSlider,  NVerb::params::dampFreq,     "e87b4a", false, 6800.0);
    attachSlider(erLevelSlider,   NVerb::params::erLevel,      "eab354", false, 50.0);
    attachSlider(bassMultSlider,  NVerb::params::bassMult,     "e87b4a", true,  1.0);
    attachSlider(highMultSlider,  NVerb::params::highMult,     "42b8d4", true,  1.0);

    // Bottom Row: Mod & Ducking
    attachSlider(modRateSlider,     NVerb::params::modRate,     "c78cff", false, 0.75);
    attachSlider(modDepthSlider,    NVerb::params::modDepth,    "c78cff", false, 32.0);
    attachSlider(duckAmountSlider,  NVerb::params::duckAmount,  "f0a038", false, 0.0);
    attachSlider(duckReleaseSlider, NVerb::params::duckRelease, "f0a038", false, 180.0);
    attachToggle(extScBtn,          NVerb::params::extSc,       "f0a038", false);

    // Bottom Row: Tail EQ
    attachSlider(hpfFreqSlider,   NVerb::params::hpfFreq,     "4ea8e8", false, 85.0);
    attachSlider(lpfFreqSlider,   NVerb::params::lpfFreq,     "eab354", false, 12500.0);
    attachSlider(lowShelfSlider,  NVerb::params::lowShelfDb,  "e87b4a", true,  0.0);
    attachSlider(highShelfSlider, NVerb::params::highShelfDb, "42b8d4", true,  0.0);

    // Bottom Row: Output & Mix
    attachSlider(widthSlider,      NVerb::params::width,      "4ea8e8", true,  100.0);
    attachSlider(outputGainSlider, NVerb::params::outputGain, "eab354", true,  0.0);
    attachSlider(mixSlider,        NVerb::params::mix,        "42c288", false, 32.0);

    // Unified Overlay Preset Browser (added last so it renders on top)
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName = "nVerb";
        adapter.filePatterns = "*.nverbpreset;*.xml";
        adapter.getUserDirectory = [] { return getUserPresetDir(); };
        adapter.listPresets = []
        {
            std::vector<nbundle::PresetEntry> entries;
            const auto& factory = NVerb::presets::kFactoryPresets;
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
                auto files = userDir.findChildFiles(juce::File::findFiles, true, "*.nverbpreset;*.xml");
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
                    updatePresetDisplay();
                    refreshControlStates();
                    return true;
                }
                statusOut = "Failed to load preset.";
                return false;
            }
            currentUserPresetPath.clear();
            processor.setCurrentProgram(entry.factoryIndex);
            statusOut = "Loaded: " + entry.name;
            updatePresetDisplay();
            refreshControlStates();
            return true;
        };
        adapter.onSaveAs = [this] { savePresetDialog(); };
        adapter.onInit = [this] {
            currentUserPresetPath.clear();
            processor.setCurrentProgram(processor.getNumPrograms() - 1); // Init Studio Hall
            updatePresetDisplay();
            refreshControlStates();
        };
        adapter.importPreset = [this](const juce::File& f, juce::String& statusOut) -> bool
        {
            if (processor.loadPresetFromFile(f))
            {
                currentUserPresetPath = f.getFullPathName();
                statusOut = "Imported: " + f.getFileNameWithoutExtension();
                updatePresetDisplay();
                refreshControlStates();
                return true;
            }
            statusOut = "Invalid preset file.";
            return false;
        };
        adapter.onPresetChanged = [this] { updatePresetDisplay(); };

        presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
        addChildComponent(*presetBrowser);
    }

    updatePresetDisplay();
    refreshControlStates();
    setSize(kBaseWidth, kBaseHeight);
    const int savedScaleIdx = nbundle::nearestScaleIndex(nbundle::loadSavedUiScale("nVerb", 1.0f), kScaleFactors);
    applyUiScale(savedScaleIdx, false);
    startTimerHz(30);
}

NVerbAudioProcessorEditor::~NVerbAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NVerbAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nVerb")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NVerbAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = juce::jlimit(0, 3, newScaleIndex);
    const float sc = kScaleFactors[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    setScaleFactor(sc);
    setSize(kBaseWidth, kBaseHeight);
    if (persist)
        nbundle::saveUiScale("nVerb", sc);
}

void NVerbAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nVerb Preset",
        getUserPresetDir().getChildFile(processor.getCurrentPresetName() + ".nverbpreset"),
        "*.nverbpreset;*.xml");

    juce::Component::SafePointer<NVerbAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 const auto file = fc.getResult();
                                 if (file != juce::File{})
                                 {
                                     if (safeThis->processor.savePresetToFile(file))
                                     {
                                         safeThis->currentUserPresetPath = file.getFullPathName();
                                         safeThis->updatePresetDisplay();
                                     }
                                 }
                             });
}

void NVerbAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    const juce::String tag = isUser ? "USER" : "FACTORY";
    const juce::String detail = isUser ? "User" : nbundle::cleanCategoryName(processor.getCurrentPresetCategory());
    presetDisplay.setContent(tag, processor.getCurrentPresetName(), detail, nbundle::theme::kGold);
}

void NVerbAudioProcessorEditor::refreshControlStates()
{
    const int activeMode = juce::jlimit(0, NVerb::params::kModeCount - 1,
                                        static_cast<int>(std::lround(getParamPlain(processor.getState(), NVerb::params::mode, 1.0f))));
    for (int i = 0; i < NVerb::params::kModeCount; ++i)
        modeBtns[static_cast<size_t>(i)].setToggleState(i == activeMode, juce::dontSendNotification);

    const bool isB = processor.isSlotBActive();
    slotABtn.setToggleState(!isB, juce::dontSendNotification);
    slotBBtn.setToggleState(isB, juce::dontSendNotification);
    copyABBtn.setButtonText(isB ? "<" : ">");
}

void NVerbAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setMeters(currentMeters);
    refreshControlStates();

    // Only repaint knob readout cards when a displayed parameter value or toggle actually changed
    uint64_t hash = 14695981039346656037ULL;
    auto mixVal = [&](double v) {
        const auto bits = static_cast<uint64_t>(std::llround(v * 1000.0));
        hash ^= bits;
        hash *= 1099511628211ULL;
    };
    mixVal(decaySlider.getValue());
    mixVal(preDelaySlider.getValue());
    mixVal(preDelaySyncBtn.getToggleState() ? 1.0 : 0.0);
    mixVal(sizeSlider.getValue());
    mixVal(diffusionSlider.getValue());
    mixVal(dampFreqSlider.getValue());
    mixVal(erLevelSlider.getValue());
    mixVal(bassMultSlider.getValue());
    mixVal(highMultSlider.getValue());
    mixVal(modRateSlider.getValue());
    mixVal(modDepthSlider.getValue());
    mixVal(duckAmountSlider.getValue());
    mixVal(duckReleaseSlider.getValue());
    mixVal(hpfFreqSlider.getValue());
    mixVal(lpfFreqSlider.getValue());
    mixVal(lowShelfSlider.getValue());
    mixVal(highShelfSlider.getValue());
    mixVal(widthSlider.getValue());
    mixVal(outputGainSlider.getValue());
    mixVal(mixSlider.getValue());
    mixVal(killDryBtn.getToggleState() ? 1.0 : 0.0);

    if (hash != lastReadoutHash)
    {
        lastReadoutHash = hash;
        repaint(0, spaceCardBounds.getY(), kBaseWidth, kBaseHeight - spaceCardBounds.getY());
    }
}

juce::String NVerbAudioProcessorEditor::fmtSec(double sec)
{
    if (sec >= 10.0)
        return juce::String(sec, 1) + " s";
    return juce::String(sec, 2) + " s";
}

juce::String NVerbAudioProcessorEditor::fmtHz(double hz)
{
    return juce::String(hz, 2) + " Hz";
}

void NVerbAudioProcessorEditor::resized()
{
    // Header Bar (y = 0..48)
    const int hy = 11;
    const int hh = 26;

    powerBtn.setBounds(134, hy, 28, hh);

    prevPresetBtn.setBounds(170, hy, 24, hh);
    presetDisplay.setBounds(196, hy, 264, hh);
    nextPresetBtn.setBounds(462, hy, 24, hh);
    savePresetBtn.setBounds(490, hy, 46, hh);

    slotABtn.setBounds(546, hy, 24, hh);
    copyABBtn.setBounds(572, hy, 22, hh);
    slotBBtn.setBounds(596, hy, 24, hh);

    undoBtn.setBounds(630, hy, 44, hh);
    redoBtn.setBounds(676, hy, 44, hh);

    freezeBtn.setBounds(734, hy, 68, hh);
    mixLockBtn.setBounds(808, hy, 76, hh);
    killDryBtn.setBounds(890, hy, 74, hh);

    scaleBtn.setBounds(kBaseWidth - 12 - 52, hy, 52, hh);

    // Middle Row (y = 58..258, h = 200)
    modeCardBounds  = { 12,  58, 196, 200 };
    oledBounds      = { 218, 58, 724, 200 };
    meterCardBounds = { 952, 58, 116, 200 };

    {
        auto inner = modeCardBounds.reduced(8, 8).withTrimmedTop(24);
        const int colGap = 6;
        const int rowGap = 7;
        const int btnW = (inner.getWidth() - colGap) / 2;
        const int btnH = (inner.getHeight() - 3 * rowGap) / 4;
        for (int i = 0; i < NVerb::params::kModeCount; ++i)
        {
            const int col = i % 2;
            const int row = i / 2;
            modeBtns[static_cast<size_t>(i)].setBounds(
                inner.getX() + col * (btnW + colGap),
                inner.getY() + row * (btnH + rowGap),
                btnW, btnH);
        }
    }

    if (oledDisplay)
        oledDisplay->setBounds(oledBounds);

    meterBridge.setBounds(meterCardBounds.withTrimmedTop(24).reduced(4, 4));

    // Bottom Row (y = 268..548, h = 280) — 4 well-spaced cards
    spaceCardBounds   = { 12,  268, 404, 280 };
    modDuckCardBounds = { 426, 268, 212, 280 };
    tailEqCardBounds  = { 648, 268, 212, 280 };
    outputCardBounds  = { 870, 268, 198, 280 };

    // Card 1: Algorithm & Space (8 knobs: clean 4x2 grid)
    {
        const int topY  = spaceCardBounds.getY() + 46;
        const int botY  = spaceCardBounds.getY() + 178;
        const int ksTop = 64;
        const int ksBot = 62;

        const int colW4 = spaceCardBounds.getWidth() / 4;
        const int c0 = spaceCardBounds.getX() + colW4 / 2;
        const int c1 = spaceCardBounds.getX() + colW4 + colW4 / 2;
        const int c2 = spaceCardBounds.getX() + 2 * colW4 + colW4 / 2;
        const int c3 = spaceCardBounds.getX() + 3 * colW4 + colW4 / 2;

        decaySlider.setBounds(c0 - ksTop / 2, topY, ksTop, ksTop);
        preDelaySlider.setBounds(c1 - ksTop / 2, topY, ksTop, ksTop);
        preDelaySyncBtn.setBounds(c1 - 24, topY + ksTop + 17, 48, 17);
        sizeSlider.setBounds(c2 - ksTop / 2, topY, ksTop, ksTop);
        diffusionSlider.setBounds(c3 - ksTop / 2, topY, ksTop, ksTop);

        dampFreqSlider.setBounds(c0 - ksBot / 2, botY, ksBot, ksBot);
        erLevelSlider.setBounds(c1 - ksBot / 2, botY, ksBot, ksBot);
        bassMultSlider.setBounds(c2 - ksBot / 2, botY, ksBot, ksBot);
        highMultSlider.setBounds(c3 - ksBot / 2, botY, ksBot, ksBot);
    }

    // Helper for 2x2 knob cards
    auto layout2x2 = [](juce::Rectangle<int> card, juce::Slider& tl, juce::Slider& tr, juce::Slider& bl, juce::Slider& br)
    {
        const int ks = 66;
        const int topY = card.getY() + 50;
        const int botY = card.getY() + 174;
        const int cL = card.getX() + card.getWidth() / 4 + 2;
        const int cR = card.getX() + (3 * card.getWidth()) / 4 - 2;

        tl.setBounds(cL - ks / 2, topY, ks, ks);
        tr.setBounds(cR - ks / 2, topY, ks, ks);
        bl.setBounds(cL - ks / 2, botY, ks, ks);
        br.setBounds(cR - ks / 2, botY, ks, ks);
    };

    layout2x2(modDuckCardBounds, modRateSlider, modDepthSlider, duckAmountSlider, duckReleaseSlider);
    extScBtn.setBounds(modDuckCardBounds.getRight() - 62, modDuckCardBounds.getY() + 6, 54, 18);

    layout2x2(tailEqCardBounds,  hpfFreqSlider, lpfFreqSlider,  lowShelfSlider,   highShelfSlider);

    // Card 4: Output & Mix (top row: Width + Output Gain, bottom row: hero Mix)
    {
        const int ksTop = 64;
        const int ksBot = 74;
        const int cL = outputCardBounds.getX() + outputCardBounds.getWidth() / 4 + 2;
        const int cR = outputCardBounds.getX() + (3 * outputCardBounds.getWidth()) / 4 - 2;
        const int cx = outputCardBounds.getCentreX();

        widthSlider.setBounds(cL - ksTop / 2, outputCardBounds.getY() + 50, ksTop, ksTop);
        outputGainSlider.setBounds(cR - ksTop / 2, outputCardBounds.getY() + 50, ksTop, ksTop);
        mixSlider.setBounds(cx - ksBot / 2, outputCardBounds.getY() + 170, ksBot, ksBot);
    }

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds());
}

void NVerbAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;

    g.fillAll(kBgObsidian);

    // Header Bar
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseWidth, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseWidth));

    drawBrandBadge(g, { 14, 4, 114, 40 }, "nVerb", "STUDIO REVERB");

    // Cards
    nbundle::drawCard(g, modeCardBounds,    "ALGORITHM",         kGold);
    nbundle::drawCard(g, meterCardBounds,   "METERS",            kEmerald);
    nbundle::drawCard(g, spaceCardBounds,   "ALGORITHM & SPACE", kGold);
    nbundle::drawCard(g, modDuckCardBounds, "MOD & DUCKING",     kModAccent);
    nbundle::drawCard(g, tailEqCardBounds,  "TAIL EQ",           kSky);
    nbundle::drawCard(g, outputCardBounds,  "OUTPUT & MIX",      kEmerald);

    // Knob Readouts: Algorithm & Space
    nbundle::drawKnobReadout(g, decaySlider, "DECAY", fmtSec(decaySlider.getValue()));

    const bool preSynced = preDelaySyncBtn.getToggleState();
    const juce::String preVal = preSynced
        ? juce::String(NVerb::params::preDelaySyncLabel(static_cast<float>(preDelaySlider.getValue())))
        : nbundle::fmtMs(preDelaySlider.getValue());
    nbundle::drawKnobReadout(g, preDelaySlider,  "PRE-DELAY", preVal);
    nbundle::drawKnobReadout(g, sizeSlider,      "SIZE",      nbundle::fmtPct(sizeSlider.getValue()));
    nbundle::drawKnobReadout(g, diffusionSlider, "DIFFUSION", nbundle::fmtPct(diffusionSlider.getValue()));
    nbundle::drawKnobReadout(g, dampFreqSlider,  "DAMPING",   nbundle::fmtFreq(dampFreqSlider.getValue()));
    nbundle::drawKnobReadout(g, erLevelSlider,   "ER LEVEL",  nbundle::fmtPct(erLevelSlider.getValue()));
    nbundle::drawKnobReadout(g, bassMultSlider,  "BASS RT60", juce::String(bassMultSlider.getValue(), 2) + "x");
    nbundle::drawKnobReadout(g, highMultSlider,  "HIGH RT60", juce::String(highMultSlider.getValue(), 2) + "x");

    // Knob Readouts: Mod & Ducking
    nbundle::drawKnobReadout(g, modRateSlider,     "MOD RATE",  fmtHz(modRateSlider.getValue()));
    nbundle::drawKnobReadout(g, modDepthSlider,    "MOD DEPTH", nbundle::fmtPct(modDepthSlider.getValue()));
    nbundle::drawKnobReadout(g, duckAmountSlider,  "DUCK",      nbundle::fmtPct(duckAmountSlider.getValue()));
    nbundle::drawKnobReadout(g, duckReleaseSlider, "DUCK REL",  nbundle::fmtMs(duckReleaseSlider.getValue()));

    // Knob Readouts: Tail EQ
    nbundle::drawKnobReadout(g, hpfFreqSlider,   "HPF",        nbundle::fmtFreq(hpfFreqSlider.getValue()));
    nbundle::drawKnobReadout(g, lpfFreqSlider,   "LPF",        nbundle::fmtFreq(lpfFreqSlider.getValue()));
    nbundle::drawKnobReadout(g, lowShelfSlider,  "LOW SHELF",  nbundle::fmtDb(lowShelfSlider.getValue(), true));
    nbundle::drawKnobReadout(g, highShelfSlider, "HIGH SHELF", nbundle::fmtDb(highShelfSlider.getValue(), true));

    // Knob Readouts: Output & Mix
    nbundle::drawKnobReadout(g, widthSlider,      "WIDTH",  nbundle::fmtPct(widthSlider.getValue()));
    nbundle::drawKnobReadout(g, outputGainSlider, "OUTPUT", nbundle::fmtDb(outputGainSlider.getValue(), true));
    nbundle::drawKnobReadout(g, mixSlider,        "MIX",    killDryBtn.getToggleState() ? "100% WET" : nbundle::fmtPct(mixSlider.getValue()));
}

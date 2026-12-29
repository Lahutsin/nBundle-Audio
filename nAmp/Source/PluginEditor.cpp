#include "PluginEditor.h"
#include "NamPresets.h"
#include <cmath>

namespace
{
constexpr int kBaseW = 1120;
constexpr int kBaseH = 620;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

juce::String fmtAmpDial(double v)
{
    return juce::String(v, 1);
}
} // namespace

//==============================================================================
// NAmpOledDisplay
//==============================================================================
NAmpOledDisplay::NAmpOledDisplay(NAmpAudioProcessor& proc)
    : processor(proc)
{
    toneCurveDb.fill(0.0f);
    totalCurveDb.fill(0.0f);
    liveSpecDb.fill(-72.0f);
    setTooltip("Drag CAB HPF / CAB LPF markers to shape cabinet bandwidth, or drop WAV/AIFF IR files (Shift+Drop for Cab B)");
}

void NAmpOledDisplay::updateData(const NAmp::MeterSnapshot& meters)
{
    latestMeters = meters;
    auto& apvts = processor.getState();

    NAmp::Processor::CurveParams cp;
    cp.ampModel  = nbundle::dsp::loadInt(apvts, NAmp::params::kAmpModel, 0);
    cp.bass      = nbundle::dsp::loadFloat(apvts, NAmp::params::kBass, 5.0f);
    cp.mid       = nbundle::dsp::loadFloat(apvts, NAmp::params::kMid, 5.0f);
    cp.treble    = nbundle::dsp::loadFloat(apvts, NAmp::params::kTreble, 5.0f);
    cp.presence  = nbundle::dsp::loadFloat(apvts, NAmp::params::kPresence, 5.0f);
    cp.depth     = nbundle::dsp::loadFloat(apvts, NAmp::params::kDepth, 5.0f);
    cp.bright    = nbundle::dsp::loadBool(apvts, NAmp::params::kBright, false);
    cp.cabOn     = nbundle::dsp::loadBool(apvts, NAmp::params::kCabOn, true);
    cp.cabA      = nbundle::dsp::loadInt(apvts, NAmp::params::kCabA, 0);
    cp.cabB      = nbundle::dsp::loadInt(apvts, NAmp::params::kCabB, 1);
    cp.cabBlend  = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabBlend, 25.0f);
    cp.cabAHpf   = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabAHpf, 75.0f);
    cp.cabALpf   = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabALpf, 9500.0f);
    cp.cabBHpf   = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabBHpf, 80.0f);
    cp.cabBLpf   = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabBLpf, 8800.0f);
    cp.cabAir    = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabAir, 30.0f);
    cp.cabBPhase = nbundle::dsp::loadBool(apvts, NAmp::params::kCabBPhase, false);

    processor.getDsp().computeCombinedResponseCurve(cp, toneCurveDb, totalCurveDb);
    processor.getDsp().getLiveSpectrumDb(liveSpecDb);
    if (showTuner)
        latestTuner = processor.getDsp().getTunerReading();
    repaint();
}

bool NAmpOledDisplay::isSupportedAudioFile(const juce::String& path)
{
    const auto ext = juce::File(path).getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aiff" || ext == ".aif" || ext == ".flac" || ext == ".nam";
}

bool NAmpOledDisplay::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isSupportedAudioFile(f))
            return true;
    return false;
}

void NAmpOledDisplay::fileDragEnter(const juce::StringArray&, int, int)
{
    isFileDragOver = true;
    repaint();
}

void NAmpOledDisplay::fileDragExit(const juce::StringArray&)
{
    isFileDragOver = false;
    repaint();
}

void NAmpOledDisplay::filesDropped(const juce::StringArray& files, int, int)
{
    isFileDragOver = false;
    const bool targetSlotB = juce::ModifierKeys::getCurrentModifiers().isShiftDown();
    for (const auto& path : files)
    {
        if (isSupportedAudioFile(path))
        {
            juce::File f(path);
            juce::String err;
            const bool loaded = f.getFileExtension().equalsIgnoreCase(".nam")
                ? processor.loadNamFile(f, err)
                : processor.loadCustomIr(f, err, targetSlotB);
            if (loaded && onIrDropped)
                onIrDropped();
            break;
        }
    }
    repaint();
}

juce::Rectangle<float> NAmpOledDisplay::getPlotBox() const noexcept
{
    const auto b = getLocalBounds().toFloat();
    return juce::Rectangle<float>(38.0f, 36.0f, b.getWidth() - 126.0f, b.getHeight() - 56.0f);
}

juce::Rectangle<float> NAmpOledDisplay::getSagMeterBox() const noexcept
{
    const auto b = getLocalBounds().toFloat();
    return juce::Rectangle<float>(b.getRight() - 78.0f, 36.0f, 66.0f, b.getHeight() - 48.0f);
}

float NAmpOledDisplay::freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::log10(std::clamp(freqHz, 20.0f, 20000.0f) / 20.0f) / 3.0f;
    return plot.getX() + norm * plot.getWidth();
}

float NAmpOledDisplay::xToFreq(float x, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return 20.0f * std::pow(1000.0f, norm);
}

float NAmpOledDisplay::dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept
{
    const float norm = std::clamp((db - minDb) / (maxDb - minDb), 0.0f, 1.0f);
    return plot.getBottom() - norm * plot.getHeight();
}

int NAmpOledDisplay::hitTestFilterHandle(juce::Point<float> pos) const noexcept
{
    auto& apvts = processor.getState();
    if (!nbundle::dsp::loadBool(apvts, NAmp::params::kCabOn, true))
        return 0;

    const auto plot = getPlotBox();
    if (!plot.expanded(12.0f, 10.0f).contains(pos))
        return 0;

    const float hpfHz = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabAHpf, 75.0f);
    const float lpfHz = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabALpf, 9500.0f);
    const float hpfX = freqToX(hpfHz, plot);
    const float lpfX = freqToX(lpfHz, plot);

    const float dHpf = std::abs(pos.x - hpfX);
    const float dLpf = std::abs(pos.x - lpfX);

    if (dHpf <= 14.0f && dHpf <= dLpf)
        return 1;
    if (dLpf <= 14.0f)
        return 2;
    return 0;
}

void NAmpOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const int hit = hitTestFilterHandle(e.position);
    if (hit != hoverHandle)
    {
        hoverHandle = hit;
        setMouseCursor(hit != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void NAmpOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (hoverHandle != 0)
    {
        hoverHandle = 0;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void NAmpOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const int hit = hitTestFilterHandle(e.position);
    if (hit == 0)
        return;

    activeHandle = hit;
    const char* pid = (hit == 1) ? NAmp::params::kCabAHpf : NAmp::params::kCabALpf;
    activeParam = processor.getState().getParameter(pid);
    if (activeParam != nullptr)
        activeParam->beginChangeGesture();
    mouseDrag(e);
}

void NAmpOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (activeHandle == 0 || activeParam == nullptr)
        return;

    const auto plot = getPlotBox();
    const float freq = xToFreq(e.position.x, plot);
    const float clamped = (activeHandle == 1)
        ? std::clamp(freq, 40.0f, 300.0f)
        : std::clamp(freq, 3000.0f, 16000.0f);
    activeParam->setValueNotifyingHost(activeParam->convertTo0to1(clamped));
    repaint();
}

void NAmpOledDisplay::mouseUp(const juce::MouseEvent&)
{
    if (activeParam != nullptr)
    {
        activeParam->endChangeGesture();
        activeParam = nullptr;
    }
    activeHandle = 0;
    repaint();
}

void NAmpOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    const int hit = hitTestFilterHandle(e.position);
    if (hit == 0)
        return;
    const char* pid = (hit == 1) ? NAmp::params::kCabAHpf : NAmp::params::kCabALpf;
    const float defVal = (hit == 1) ? 75.0f : 9500.0f;
    if (auto* p = processor.getState().getParameter(pid))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(defVal));
        p->endChangeGesture();
    }
    repaint();
}

void NAmpOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();
    auto& apvts = processor.getState();

    const int   ampModel = std::clamp(nbundle::dsp::loadInt(apvts, NAmp::params::kAmpModel, 0), 0, NAmp::params::kAmpModelCount - 1);
    const int   osIdx    = std::clamp(nbundle::dsp::loadInt(apvts, NAmp::params::kOversampling, 1), 0, NAmp::params::kOsCount - 1);
    const bool  odOn     = nbundle::dsp::loadBool(apvts, NAmp::params::kOdOn, false);
    const bool  cabOn    = nbundle::dsp::loadBool(apvts, NAmp::params::kCabOn, true);
    const int   cabA     = std::clamp(nbundle::dsp::loadInt(apvts, NAmp::params::kCabA, 0), 0, NAmp::params::kCabCount - 1);
    const int   cabB     = std::clamp(nbundle::dsp::loadInt(apvts, NAmp::params::kCabB, 1), 0, NAmp::params::kCabCount - 1);
    const float cabBlend = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabBlend, 25.0f);
    const float cabAHpf  = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabAHpf, 75.0f);
    const float cabALpf  = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabALpf, 9500.0f);
    const bool  cabBInv  = nbundle::dsp::loadBool(apvts, NAmp::params::kCabBPhase, false);

    drawOledFrame(g, bounds, isFileDragOver ? kCyan : (cabOn ? kGold : kAmber), 7.0f);

    // Top OLED Status Strip
    auto drawPill = [&](float x, float y, float w, float h, const juce::String& text, juce::Colour col, bool lit)
    {
        const juce::Rectangle<float> r(x, y, w, h);
        g.setColour(lit ? col.withAlpha(0.18f) : kCtrlBg.withAlpha(0.65f));
        g.fillRoundedRectangle(r, 3.5f);
        g.setColour(lit ? col.withAlpha(0.75f) : kCardBorder);
        g.drawRoundedRectangle(r, 3.5f, 0.9f);
        g.setFont(makeUiFont(9.0f, true));
        g.setColour(lit ? col.brighter(0.20f) : kTextDim);
        g.drawFittedText(text, r.toNearestInt().reduced(4, 0), juce::Justification::centred, 1);
    };

    const bool namOn = processor.getDsp().isNamActive();
    const juce::String ampBadge = namOn
        ? ("NAM: " + processor.getDsp().getNamModelName())
        : (juce::String(NAmp::params::kAmpModelNames[static_cast<size_t>(ampModel)]).toUpperCase()
           + "  [" + juce::String(NAmp::params::kOsNames[static_cast<size_t>(osIdx)]) + "]");
    drawPill(12.0f, 8.0f, 198.0f, 20.0f, ampBadge, namOn ? kCyan : kGold, true);

    // Gate Open/Closed LED Pill
    {
        const juce::Rectangle<float> gr(218.0f, 8.0f, 96.0f, 20.0f);
        const auto gCol = latestMeters.gateOpen ? kEmerald : kCoral;
        g.setColour(gCol.withAlpha(0.14f));
        g.fillRoundedRectangle(gr, 3.5f);
        g.setColour(gCol.withAlpha(0.70f));
        g.drawRoundedRectangle(gr, 3.5f, 0.9f);
        g.setColour(gCol);
        g.fillEllipse(gr.getX() + 7.0f, gr.getCentreY() - 3.0f, 6.0f, 6.0f);
        g.setFont(makeUiFont(8.8f, true));
        g.setColour(gCol.brighter(0.18f));
        g.drawText(latestMeters.gateOpen ? "GATE OPEN" : "GATE SHUT",
                   gr.toNearestInt().withTrimmedLeft(16), juce::Justification::centredLeft);
    }

    drawPill(322.0f, 8.0f, 74.0f, 20.0f, odOn ? "OD BOOST" : "OD OFF", kEmerald, odOn);

    // Cab A / Cab B Blend Badge
    const juce::String cabAName = latestMeters.customCabAActive
        ? ("WAV: " + processor.getDsp().getCustomIrName(false))
        : juce::String(NAmp::params::kCabShortNames[static_cast<size_t>(cabA)]);
    const juce::String cabBName = latestMeters.customCabBActive
        ? ("WAV: " + processor.getDsp().getCustomIrName(true))
        : juce::String(NAmp::params::kCabShortNames[static_cast<size_t>(cabB)]);

    const int pctB = juce::roundToInt(cabBlend);
    const int pctA = 100 - pctB;
    const juce::String cabBadge = !cabOn
        ? "CABINET BYPASSED (DIRECT AMP HEAD OUT)"
        : ("A: " + cabAName + " " + juce::String(pctA) + "%   +   B: " + cabBName + " " + juce::String(pctB) + "%" + (cabBInv ? " [INV]" : ""));
    const auto cabCol = !cabOn ? kAmber : ((latestMeters.customCabAActive || latestMeters.customCabBActive) ? kCyan : kSky);
    drawPill(404.0f, 8.0f, bounds.getWidth() - 492.0f, 20.0f, cabBadge, cabCol, true);

    // Main Frequency Response & Live Spectrum Plot
    const auto plot = getPlotBox();
    g.setColour(kBgObsidian.withAlpha(0.55f));
    g.fillRoundedRectangle(plot, 4.0f);
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawRoundedRectangle(plot, 4.0f, 0.8f);

    // Grid lines (Frequency & dB)
    g.setFont(makeMonoFont(8.2f));
    for (float db : { 12.0f, 0.0f, -12.0f, -24.0f })
    {
        const float y = dbToY(db, plot, kMinDb, kMaxDb);
        g.setColour(db == 0.0f ? kBorderLight.withAlpha(0.65f) : kCardBorder.withAlpha(0.45f));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX() + 1.0f, plot.getRight() - 1.0f);
        g.setColour(kTextDim);
        g.drawText((db > 0 ? "+" : "") + juce::String(static_cast<int>(db)),
                   4, juce::roundToInt(y - 5.0f), 30, 10, juce::Justification::centredRight);
    }

    const std::array<float, 8> gridFreqs { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
    const std::array<const char*, 8> gridLabels { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
    for (size_t i = 0; i < gridFreqs.size(); ++i)
    {
        const float x = freqToX(gridFreqs[i], plot);
        g.setColour(kCardBorder.withAlpha(0.42f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY() + 1.0f, plot.getBottom() - 1.0f);
        g.setColour(kTextDim);
        g.drawText(gridLabels[i], juce::roundToInt(x - 16.0f), juce::roundToInt(plot.getBottom() + 2.0f),
                   32, 12, juce::Justification::centred);
    }

    // Clip curves to plot well
    {
        juce::Graphics::ScopedSaveState clipState(g);
        g.reduceClipRegion(plot.reduced(1.0f).toNearestInt());

        // 1. Live Post-Amp Output Spectrum
        juce::Path specPath;
        for (int i = 0; i < NAmp::Processor::kCurvePoints; ++i)
        {
            const float f = NAmp::Processor::curveIndexToFreq(i);
            const float x = freqToX(f, plot);
            const float y = dbToY(liveSpecDb[static_cast<size_t>(i)] + 18.0f, plot, -54.0f, 12.0f);
            if (i == 0)
            {
                specPath.startNewSubPath(x, plot.getBottom());
                specPath.lineTo(x, y);
            }
            else
            {
                specPath.lineTo(x, y);
            }
        }
        specPath.lineTo(plot.getRight(), plot.getBottom());
        specPath.closeSubPath();
        g.setGradientFill(juce::ColourGradient(kSky.withAlpha(0.24f), plot.getX(), plot.getY(),
                                               kSky.withAlpha(0.02f), plot.getX(), plot.getBottom(), false));
        g.fillPath(specPath);

        // 2. Subtle Tone Stack Curve (Sky)
        juce::Path tonePath;
        for (int i = 0; i < NAmp::Processor::kCurvePoints; ++i)
        {
            const float f = NAmp::Processor::curveIndexToFreq(i);
            const float x = freqToX(f, plot);
            const float y = dbToY(toneCurveDb[static_cast<size_t>(i)], plot, kMinDb, kMaxDb);
            if (i == 0) tonePath.startNewSubPath(x, y);
            else        tonePath.lineTo(x, y);
        }
        g.setColour(kSky.withAlpha(0.45f));
        g.strokePath(tonePath, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // 3. Combined Tone Stack + Dual Cab IR Curve (Glowing Champagne Gold)
        juce::Path totalPath;
        juce::Path totalFill;
        for (int i = 0; i < NAmp::Processor::kCurvePoints; ++i)
        {
            const float f = NAmp::Processor::curveIndexToFreq(i);
            const float x = freqToX(f, plot);
            const float y = dbToY(totalCurveDb[static_cast<size_t>(i)], plot, kMinDb, kMaxDb);
            if (i == 0)
            {
                totalPath.startNewSubPath(x, y);
                totalFill.startNewSubPath(x, plot.getBottom());
                totalFill.lineTo(x, y);
            }
            else
            {
                totalPath.lineTo(x, y);
                totalFill.lineTo(x, y);
            }
        }
        totalFill.lineTo(plot.getRight(), plot.getBottom());
        totalFill.closeSubPath();

        const auto curveCol = cabOn ? kGold : kAmber;
        g.setGradientFill(juce::ColourGradient(curveCol.withAlpha(0.18f), plot.getX(), plot.getY(),
                                               curveCol.withAlpha(0.01f), plot.getX(), plot.getBottom(), false));
        g.fillPath(totalFill);
        drawGlowingPath(g, totalPath, curveCol, 2.1f, 0.26f);

        // 4. Draggable CAB HPF & CAB LPF Interactive Markers
        if (cabOn)
        {
            auto drawFilterMarker = [&](float freqHz, const juce::String& label, juce::Colour col, bool hot)
            {
                const float hx = freqToX(freqHz, plot);
                g.setColour(col.withAlpha(hot ? 0.90f : 0.48f));
                g.drawVerticalLine(juce::roundToInt(hx), plot.getY() + 2.0f, plot.getBottom() - 2.0f);

                const float hy = plot.getY() + 22.0f;
                const float r = hot ? 6.5f : 5.2f;
                g.setColour(col.withAlpha(hot ? 0.35f : 0.20f));
                g.fillEllipse(hx - r * 1.7f, hy - r * 1.7f, r * 3.4f, r * 3.4f);
                g.setColour(kBgObsidian);
                g.fillEllipse(hx - r, hy - r, r * 2.0f, r * 2.0f);
                g.setColour(hot ? kTextMain : col);
                g.drawEllipse(hx - r, hy - r, r * 2.0f, r * 2.0f, 1.8f);

                const juce::String txt = label + " " + nbundle::fmtFreq(freqHz);
                g.setFont(makeMonoFont(8.5f, true));
                const int tw = 74;
                const int tx = juce::jlimit(juce::roundToInt(plot.getX() + 4.0f),
                                            juce::roundToInt(plot.getRight() - tw - 4.0f),
                                            juce::roundToInt(hx - tw * 0.5f));
                g.setColour(kBgObsidian.withAlpha(0.80f));
                g.fillRoundedRectangle(static_cast<float>(tx), plot.getY() + 3.0f, static_cast<float>(tw), 13.0f, 3.0f);
                g.setColour(hot ? kTextMain : col.brighter(0.15f));
                g.drawText(txt, tx, juce::roundToInt(plot.getY() + 3.0f), tw, 13, juce::Justification::centred);
            };

            drawFilterMarker(cabAHpf, "HPF", kEmerald, hoverHandle == 1 || activeHandle == 1);
            drawFilterMarker(cabALpf, "LPF", kCoral,   hoverHandle == 2 || activeHandle == 2);
        }
    }

    // Power Tube Sag Meter (Right strip inside OLED)
    const auto sagBox = getSagMeterBox();
    g.setColour(kBgObsidian.withAlpha(0.75f));
    g.fillRoundedRectangle(sagBox, 4.5f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(sagBox, 4.5f, 0.9f);

    g.setFont(makeUiFont(8.2f, true));
    g.setColour(kAmber);
    g.drawText("TUBE SAG", sagBox.toNearestInt().withHeight(14).translated(0, 3), juce::Justification::centred);

    const auto barArea = sagBox.reduced(16.0f, 22.0f).translated(0.0f, -2.0f);
    constexpr int segs = 14;
    const float sh = barArea.getHeight() / static_cast<float>(segs);
    const float sagNorm = std::clamp(latestMeters.sagDb / 9.0f, 0.0f, 1.0f);

    for (int i = 0; i < segs; ++i)
    {
        const float segFrac = static_cast<float>(i + 1) / static_cast<float>(segs);
        const bool lit = sagNorm >= (segFrac - 0.04f);
        const float sy = barArea.getBottom() - static_cast<float>(i + 1) * sh;
        const auto sCol = (segFrac > 0.72f) ? kCoral : ((segFrac > 0.42f) ? kAmber : kGold);
        g.setColour(lit ? sCol : kCtrlBg);
        g.fillRoundedRectangle(barArea.getX(), sy + 1.0f, barArea.getWidth(), std::max(2.0f, sh - 2.2f), 1.5f);
    }

    g.setFont(makeMonoFont(9.0f, true));
    g.setColour(latestMeters.sagDb > 0.2f ? kAmber : kTextMuted);
    g.drawText(juce::String(latestMeters.sagDb, 1) + " dB",
               sagBox.toNearestInt().removeFromBottom(16), juce::Justification::centred);

    if (isFileDragOver)
    {
        g.setColour(kCyan.withAlpha(0.16f));
        g.fillRoundedRectangle(bounds.reduced(2.0f), 6.0f);
        g.setFont(makeUiFont(14.0f, true));
        g.setColour(kCyan.brighter(0.2f));
        g.drawText("DROP .NAM PROFILE OR WAV CABINET IR (SHIFT FOR CAB B)",
                   bounds.toNearestInt(), juce::Justification::centred);
    }

    // Chromatic Tuner Overlay inside OLED when TUNER is toggled ON
    if (showTuner)
    {
        const auto tBox = plot.reduced(120.0f, 10.0f);
        g.setColour(juce::Colour::fromRGBA(10, 13, 19, 240));
        g.fillRoundedRectangle(tBox, 7.0f);
        g.setColour(kCyan.withAlpha(0.8f));
        g.drawRoundedRectangle(tBox, 7.0f, 1.3f);

        static constexpr std::array<const char*, 12> kNotes { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        juce::String noteStr = "--";
        juce::String hzStr = "PLAY A NOTE";
        juce::String ctStr = "0.0 ct";
        float cents = 0.0f;
        bool inTune = false;
        if (latestTuner.locked && latestTuner.detectedHz > 20.0f)
        {
            const int pc = ((latestTuner.midiNote % 12) + 12) % 12;
            const int oct = (latestTuner.midiNote / 12) - 1;
            noteStr = juce::String(kNotes[static_cast<size_t>(pc)]) + juce::String(oct);
            hzStr = juce::String(latestTuner.detectedHz, 2) + " Hz";
            cents = std::clamp(latestTuner.centsError, -50.0f, 50.0f);
            ctStr = (cents >= 0.0f ? "+" : "") + juce::String(cents, 1) + " ct";
            inTune = std::abs(cents) < 3.5f;
        }

        g.setFont(makeUiFont(9.5f, true));
        g.setColour(kCyan);
        g.drawText("CHROMATIC DI TUNER", tBox.toNearestInt().reduced(10, 6).removeFromTop(14), juce::Justification::centred);

        g.setFont(makeUiFont(36.0f, true));
        g.setColour(inTune ? kEmerald : (latestTuner.locked ? kGold : kTextMuted));
        g.drawText(noteStr, tBox.toNearestInt().withY(juce::roundToInt(tBox.getY() + 20.0f)).withHeight(42), juce::Justification::centred);

        g.setFont(makeMonoFont(10.5f, true));
        g.setColour(kTextMain);
        g.drawText(hzStr + "   |   " + ctStr,
                   tBox.toNearestInt().withY(juce::roundToInt(tBox.getY() + 64.0f)).withHeight(16), juce::Justification::centred);

        // Strobe/needle cents bar (-50..+50 ct)
        const auto bar = juce::Rectangle<float>(tBox.getX() + 28.0f, tBox.getBottom() - 28.0f, tBox.getWidth() - 56.0f, 12.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(bar, 4.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(bar, 4.0f, 1.0f);
        g.setColour(kEmerald.withAlpha(0.65f));
        g.drawVerticalLine(juce::roundToInt(bar.getCentreX()), bar.getY() - 3.0f, bar.getBottom() + 3.0f);
        if (latestTuner.locked)
        {
            const float nx = bar.getCentreX() + (cents / 50.0f) * (bar.getWidth() * 0.48f);
            g.setColour(inTune ? kEmerald : (std::abs(cents) < 12.0f ? kGold : kCoral));
            g.fillRoundedRectangle(nx - 4.0f, bar.getY() + 1.0f, 8.0f, bar.getHeight() - 2.0f, 2.5f);
        }
    }
}

//==============================================================================
// NAmpAudioProcessorEditor
//==============================================================================
NAmpAudioProcessorEditor::NAmpAudioProcessorEditor(NAmpAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header Bar Controls
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "eab354");
    powerBtn.setTooltip("Master Power / True PDC-Matched Bypass");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NAmp::params::kPower, powerBtn);
    addAndMakeVisible(powerBtn);

    prevPresetBtn.setTooltip("Previous factory preset");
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

    nextPresetBtn.setTooltip("Next factory preset");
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

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.setTooltip("Save current rig as a user preset");
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("accent", "eab354");
    slotABtn.setTooltip("Compare Slot A");
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    addAndMakeVisible(slotABtn);

    copyABBtn.setTooltip("Copy active A/B slot to inactive slot");
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(copyABBtn);

    slotBBtn.getProperties().set("accent", "4ea8e8");
    slotBBtn.setTooltip("Compare Slot B");
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    addAndMakeVisible(slotBBtn);

    undoBtn.setTooltip("Undo last parameter change");
    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);

    redoBtn.setTooltip("Redo parameter change");
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(redoBtn);

    namBtn.getProperties().set("accent", "42b8d4");
    namBtn.setTooltip("Load Neural Amp Modeler (.nam WaveNet/LSTM) file, or right-click to clear");
    namBtn.onClick = [this]
    {
        juce::PopupMenu m;
        m.addSectionHeader("BUILT-IN NEURAL AMP MODELS (.nam)");
        const juce::String curPath = processor.getLoadedNamPath();
        for (int i = 0; i < NAmp::nam_presets::kBuiltInNamCount; ++i)
        {
            const auto& sp = NAmp::nam_presets::kBuiltInNamSpecs[static_cast<size_t>(i)];
            const bool isTicked = processor.getDsp().isNamActive() && curPath == ("builtin:" + juce::String(i));
            m.addItem(100 + i, juce::String(sp.name) + "  [" + sp.category + "]", true, isTicked);
        }
        m.addSeparator();
        m.addItem(1, "Load Custom .nam File...");
        m.addItem(2, "Clear .nam (Return to Built-In Tube DSP)", processor.getDsp().isNamActive());

        juce::Component::SafePointer<NAmpAudioProcessorEditor> safeThis(this);
        m.showMenuAsync(juce::PopupMenu::Options(), [safeThis](int c)
        {
            if (safeThis == nullptr || c <= 0) return;
            if (c >= 100 && c < 100 + NAmp::nam_presets::kBuiltInNamCount)
            {
                juce::String err;
                safeThis->processor.loadBuiltInNamPreset(c - 100, err);
                safeThis->refreshControlStates();
            }
            else if (c == 1)
                safeThis->loadNamDialog();
            else if (c == 2)
            {
                safeThis->processor.clearNamModel();
                safeThis->refreshControlStates();
            }
        });
    };
    addAndMakeVisible(namBtn);

    tunerBtn.setClickingTogglesState(true);
    tunerBtn.getProperties().set("accent", "42c288");
    tunerBtn.setTooltip("Toggle built-in Chromatic Guitar/Bass DI Tuner");
    tunerBtn.onClick = [this]
    {
        if (oledDisplay)
            oledDisplay->setShowTuner(tunerBtn.getToggleState());
    };
    addAndMakeVisible(tunerBtn);

    pedalsBtn.setClickingTogglesState(true);
    pedalsBtn.getProperties().set("accent", "c78cff");
    pedalsBtn.setTooltip("Switch between Amp/Cab Rack and Pre/Post Pedalboard (Comp, OD, Chorus, Delay)");
    pedalsBtn.onClick = [this] { setPedalboardMode(pedalsBtn.getToggleState()); };
    addAndMakeVisible(pedalsBtn);

    osBtn.getProperties().set("accent", "42b8d4");
    osBtn.setTooltip("Switch Oversampling quality (2x HQ / 4x HQ) with automatic host PDC");
    osBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NAmp::params::kOversampling, 1);
        nbundle::dsp::setParamPlain(processor.getState(), NAmp::params::kOversampling, cur == 0 ? 1.0f : 0.0f);
        refreshControlStates();
    };
    addAndMakeVisible(osBtn);

    cabOnBtn.getProperties().set("accent", "42c288");
    cabOnBtn.setTooltip("Enable or Bypass Dual Cabinet IR Engine (bypass for external IRs / nConv)");
    cabOnAtt = std::make_unique<ButtonAttachment>(apvts, NAmp::params::kCabOn, cabOnBtn);
    addAndMakeVisible(cabOnBtn);

    scaleBtn.setTooltip("Cycle UI scale (75% - 150%)");
    scaleBtn.onClick = [this]
    {
        applyUiScale((scaleIndex + 1) % static_cast<int>(kScales.size()), true);
    };
    addAndMakeVisible(scaleBtn);

    // OLED & MeterBridge
    oledDisplay = std::make_unique<NAmpOledDisplay>(processor);
    oledDisplay->onIrDropped = [this] { refreshControlStates(); };
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    auto initKnob = [this](juce::Slider& s, const juce::String& accent, double defVal,
                           const juce::String& tip, bool bipolar = false, bool hero = false)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        if (hero)
            s.getProperties().set("hero", true);
        s.setTooltip(tip);
        addAndMakeVisible(s);
    };

    // Card 1: PRE-FX (GATE + OVERDRIVE)
    odOnBtn.getProperties().set("accent", "42c288");
    odOnBtn.setTooltip("Engage Pre-Amp Tube Screamer Overdrive Pedal (720 Hz tightener + diode clip)");
    odOnAtt = std::make_unique<ButtonAttachment>(apvts, NAmp::params::kOdOn, odOnBtn);
    addAndMakeVisible(odOnBtn);

    initKnob(inputSlider,      "eab354",  0.0, "Input trim gain (-24 to +24 dB)", true);
    initKnob(gateThreshSlider, "42c288", -68.0, "Tight Noise Gate threshold (-80 to -20 dB; -80 dB = off)");
    initKnob(odDriveSlider,    "42c288", 45.0, "Overdrive pedal diode saturation amount");
    initKnob(odToneSlider,     "42c288", 55.0, "Overdrive pedal mid-hump & tone brightness");
    initKnob(odLevelSlider,    "42c288", 65.0, "Overdrive pedal boost output level");

    inputAtt      = std::make_unique<SliderAttachment>(apvts, NAmp::params::kInput, inputSlider);
    gateThreshAtt = std::make_unique<SliderAttachment>(apvts, NAmp::params::kGateThresh, gateThreshSlider);
    odDriveAtt    = std::make_unique<SliderAttachment>(apvts, NAmp::params::kOdDrive, odDriveSlider);
    odToneAtt     = std::make_unique<SliderAttachment>(apvts, NAmp::params::kOdTone, odToneSlider);
    odLevelAtt    = std::make_unique<SliderAttachment>(apvts, NAmp::params::kOdLevel, odLevelSlider);

    // Card 2: AMP HEAD
    for (int i = 0; i < NAmp::params::kAmpModelCount; ++i)
    {
        auto& btn = ampModelBtns[static_cast<size_t>(i)];
        btn.setButtonText(NAmp::params::kAmpModelShortNames[static_cast<size_t>(i)]);
        btn.getProperties().set("accent", "eab354");
        btn.setTooltip(NAmp::params::kAmpModelNames[static_cast<size_t>(i)]);
        btn.onClick = [this, i]
        {
            processor.clearNamModel();
            nbundle::dsp::setParamPlain(processor.getState(), NAmp::params::kAmpModel, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    brightBtn.getProperties().set("accent", "4ea8e8");
    brightBtn.setTooltip("Preamp Bright Cap Switch (+4.8 dB upper-mid sparkle)");
    brightAtt = std::make_unique<ButtonAttachment>(apvts, NAmp::params::kBright, brightBtn);
    addAndMakeVisible(brightBtn);

    initKnob(gainSlider,     "eab354", 4.5, "Preamp tube gain", false, true);
    initKnob(bassSlider,     "e87b4a", 5.0, "Tone Stack Bass");
    initKnob(midSlider,      "4ea8e8", 5.0, "Tone Stack Mid");
    initKnob(trebleSlider,   "c78cff", 5.0, "Tone Stack Treble");
    initKnob(presenceSlider, "42b8d4", 5.0, "Power Amp Negative-Feedback Presence");
    initKnob(depthSlider,    "e87b4a", 5.0, "Power Amp Negative-Feedback Depth / Resonance");
    initKnob(masterSlider,   "eab354", 5.5, "Master Volume (drives virtual Power Tube Saturation & Power Supply Sag)", false, true);

    gainAtt     = std::make_unique<SliderAttachment>(apvts, NAmp::params::kGain, gainSlider);
    bassAtt     = std::make_unique<SliderAttachment>(apvts, NAmp::params::kBass, bassSlider);
    midAtt      = std::make_unique<SliderAttachment>(apvts, NAmp::params::kMid, midSlider);
    trebleAtt   = std::make_unique<SliderAttachment>(apvts, NAmp::params::kTreble, trebleSlider);
    presenceAtt = std::make_unique<SliderAttachment>(apvts, NAmp::params::kPresence, presenceSlider);
    depthAtt    = std::make_unique<SliderAttachment>(apvts, NAmp::params::kDepth, depthSlider);
    masterAtt   = std::make_unique<SliderAttachment>(apvts, NAmp::params::kMaster, masterSlider);

    // Card 3: DUAL CABINET IR MIXER
    for (int i = 0; i < NAmp::params::kCabCount; ++i)
    {
        cabABox.addItem(NAmp::params::kCabNames[static_cast<size_t>(i)], i + 1);
        cabBBox.addItem(NAmp::params::kCabNames[static_cast<size_t>(i)], i + 1);
    }
    cabABox.setTooltip("Select Built-in Studio Cabinet A IR");
    cabABox.onChange = [this]
    {
        const int id = cabABox.getSelectedId();
        if (id >= 1 && id <= NAmp::params::kCabCount)
        {
            processor.selectBuiltInCab(id - 1, false);
            refreshControlStates();
        }
    };
    addAndMakeVisible(cabABox);

    loadCabABtn.getProperties().set("accent", "42b8d4");
    loadCabABtn.setTooltip("Load custom WAV/AIFF/FLAC impulse response into Cabinet A");
    loadCabABtn.onClick = [this] { loadCustomIrDialog(false); };
    addAndMakeVisible(loadCabABtn);

    cabBBox.setTooltip("Select Built-in Studio Cabinet B IR");
    cabBBox.onChange = [this]
    {
        const int id = cabBBox.getSelectedId();
        if (id >= 1 && id <= NAmp::params::kCabCount)
        {
            processor.selectBuiltInCab(id - 1, true);
            refreshControlStates();
        }
    };
    addAndMakeVisible(cabBBox);

    loadCabBBtn.getProperties().set("accent", "42b8d4");
    loadCabBBtn.setTooltip("Load custom WAV/AIFF/FLAC impulse response into Cabinet B");
    loadCabBBtn.onClick = [this] { loadCustomIrDialog(true); };
    addAndMakeVisible(loadCabBBtn);

    cabBPhaseBtn.getProperties().set("accent", "e87b4a");
    cabBPhaseBtn.setTooltip("Invert polarity (180 deg) of Cabinet B");
    cabBPhaseAtt = std::make_unique<ButtonAttachment>(apvts, NAmp::params::kCabBPhase, cabBPhaseBtn);
    addAndMakeVisible(cabBPhaseBtn);

    initKnob(cabBlendSlider, "4ea8e8", 25.0, "Blend between Cabinet A (0%) and Cabinet B (100%)");
    initKnob(cabAHpfSlider,  "42c288", 75.0, "Cabinet A High-Pass Filter (40 - 300 Hz)");
    initKnob(cabALpfSlider,  "e87b4a", 9500.0, "Cabinet A Low-Pass Filter (3 - 16 kHz)");
    initKnob(cabAirSlider,   "42b8d4", 30.0, "Mic Distance & Open Air");
    initKnob(cabBHpfSlider,  "42c288", 80.0, "Cabinet B High-Pass Filter (40 - 300 Hz)");
    initKnob(cabBLpfSlider,  "e87b4a", 8800.0, "Cabinet B Low-Pass Filter (3 - 16 kHz)");
    initKnob(roomMixSlider,  "c78cff", 18.0, "Stereo Studio Room Mic Ambience");
    initKnob(outputSlider,   "eab354", 0.0, "Master Output Level (-24 to +24 dB)", true);

    cabBlendAtt = std::make_unique<SliderAttachment>(apvts, NAmp::params::kCabBlend, cabBlendSlider);
    cabAHpfAtt  = std::make_unique<SliderAttachment>(apvts, NAmp::params::kCabAHpf, cabAHpfSlider);
    cabALpfAtt  = std::make_unique<SliderAttachment>(apvts, NAmp::params::kCabALpf, cabALpfSlider);
    cabBHpfAtt  = std::make_unique<SliderAttachment>(apvts, NAmp::params::kCabBHpf, cabBHpfSlider);
    cabBLpfAtt  = std::make_unique<SliderAttachment>(apvts, NAmp::params::kCabBLpf, cabBLpfSlider);
    cabAirAtt   = std::make_unique<SliderAttachment>(apvts, NAmp::params::kCabAir, cabAirSlider);
    roomMixAtt  = std::make_unique<SliderAttachment>(apvts, NAmp::params::kRoomMix, roomMixSlider);
    outputAtt   = std::make_unique<SliderAttachment>(apvts, NAmp::params::kOutput, outputSlider);

    // Pedalboard View Controls (hidden until PEDALS tab is active)
    auto initPedalKnob = [this](juce::Slider& s, const juce::String& accent, double defVal, const juce::String& tip)
    {
        nbundle::configureRotary(s, accent, false, defVal);
        s.setTooltip(tip);
        addChildComponent(s);
    };
    compOnBtn.getProperties().set("accent", "eab354");
    addChildComponent(compOnBtn);
    compOnAtt = std::make_unique<ButtonAttachment>(apvts, NAmp::params::kCompOn, compOnBtn);
    initPedalKnob(compAmtSlider, "eab354", 45.0, "Pre-Amp Optical/Studio Compressor Sustain");
    compAmtAtt = std::make_unique<SliderAttachment>(apvts, NAmp::params::kCompAmt, compAmtSlider);

    chorusOnBtn.getProperties().set("accent", "4ea8e8");
    addChildComponent(chorusOnBtn);
    chorusOnAtt = std::make_unique<ButtonAttachment>(apvts, NAmp::params::kChorusOn, chorusOnBtn);
    initPedalKnob(chorusMixSlider, "4ea8e8", 35.0, "Post-Cab Stereo Analog Chorus Depth/Mix");
    chorusMixAtt = std::make_unique<SliderAttachment>(apvts, NAmp::params::kChorusMix, chorusMixSlider);

    delayOnBtn.getProperties().set("accent", "c78cff");
    addChildComponent(delayOnBtn);
    delayOnAtt = std::make_unique<ButtonAttachment>(apvts, NAmp::params::kDelayOn, delayOnBtn);
    initPedalKnob(delayMsSlider,  "c78cff", 340.0, "Post-Cab Stereo Tape Ping-Pong Delay Time (ms)");
    initPedalKnob(delayFbSlider,  "c78cff",  38.0, "Delay Feedback Repeats");
    initPedalKnob(delayMixSlider, "c78cff",  28.0, "Delay Wet Mix");
    delayMsAtt  = std::make_unique<SliderAttachment>(apvts, NAmp::params::kDelayMs,  delayMsSlider);
    delayFbAtt  = std::make_unique<SliderAttachment>(apvts, NAmp::params::kDelayFb,  delayFbSlider);
    delayMixAtt = std::make_unique<SliderAttachment>(apvts, NAmp::params::kDelayMix, delayMixSlider);

    // Unified PresetBrowser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nAmp";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& spec = NAmp::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = spec.name;
            e.category = spec.category;
            e.isUser = false;
            e.factoryIndex = i;
            entries.push_back(std::move(e));
        }

        const auto userDir = getUserPresetDir();
        if (userDir.isDirectory())
        {
            for (const auto& f : userDir.findChildFiles(juce::File::findFiles, false, "*.xml"))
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
                statusOut = "Loaded " + entry.name;
                return true;
            }
            statusOut = "Failed to load preset.";
            return false;
        }
        processor.setCurrentProgram(entry.factoryIndex);
        currentUserPresetPath.clear();
        statusOut = "Loaded " + entry.name;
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
    adapter.importPreset = [this](const juce::File& file, juce::String& statusOut)
    {
        if (processor.loadPresetFromFile(file))
        {
            currentUserPresetPath = file.getFullPathName();
            statusOut = "Imported " + file.getFileNameWithoutExtension();
            return true;
        }
        statusOut = "Invalid preset XML.";
        return false;
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this]
    {
        updatePresetDisplay();
        refreshControlStates();
    };
    adapter.deletePreset = [this](const nbundle::PresetEntry& entry, juce::String& statusOut)
    {
        if (!entry.isUser || !entry.file.existsAsFile())
            return false;
        if (entry.file.deleteFile())
        {
            if (currentUserPresetPath == entry.file.getFullPathName())
                currentUserPresetPath.clear();
            statusOut = "Deleted " + entry.name;
            return true;
        }
        statusOut = "Could not delete file.";
        return false;
    };
    adapter.renamePreset = [this](const nbundle::PresetEntry& entry, const juce::String& newName, juce::String& statusOut)
    {
        if (!entry.isUser || !entry.file.existsAsFile())
            return false;
        const auto clean = newName.trim().retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-()");
        if (clean.isEmpty())
            return false;
        const auto dst = entry.file.getParentDirectory().getChildFile(clean + ".xml");
        if (dst.existsAsFile() && dst != entry.file)
        {
            statusOut = "A preset with that name already exists.";
            return false;
        }
        if (entry.file.moveFileTo(dst))
        {
            if (currentUserPresetPath == entry.file.getFullPathName())
                currentUserPresetPath = dst.getFullPathName();
            statusOut = "Renamed to " + clean;
            return true;
        }
        statusOut = "Rename failed.";
        return false;
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    const float savedScale = nbundle::loadSavedUiScale("nAmp", 1.0f, 0.75f, 1.5f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    applyUiScale(scaleIndex, false);

    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NAmpAudioProcessorEditor::~NAmpAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NAmpAudioProcessorEditor::getUserPresetDir()
{
    auto dir = nbundle::getCanonicalUserPresetsDir("nAmp");
    dir.createDirectory();
    return dir;
}

void NAmpAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, static_cast<int>(kScales.size()) - 1);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    setScaleFactor(sc);
    setSize(kBaseW, kBaseH);
    if (persist)
        nbundle::saveUiScale("nAmp", sc);
}

void NAmpAudioProcessorEditor::savePresetDialog()
{
    auto dir = getUserPresetDir();
    fileChooser = std::make_unique<juce::FileChooser>("Save nAmp Preset", dir, "*.xml");
    juce::Component::SafePointer<NAmpAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto file = fc.getResult();
                                 if (file == juce::File())
                                     return;
                                 if (!file.hasFileExtension(".xml"))
                                     file = file.withFileExtension(".xml");
                                 if (safeThis->processor.savePresetToFile(file))
                                 {
                                     safeThis->currentUserPresetPath = file.getFullPathName();
                                     safeThis->updatePresetDisplay();
                                 }
                             });
}

void NAmpAudioProcessorEditor::loadCustomIrDialog(bool slotB)
{
    const auto startDir = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    fileChooser = std::make_unique<juce::FileChooser>(
        slotB ? "Load Custom Cabinet B IR (.wav / .aiff / .flac)" : "Load Custom Cabinet A IR (.wav / .aiff / .flac)",
        startDir, "*.wav;*.aiff;*.aif;*.flac");

    juce::Component::SafePointer<NAmpAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis, slotB](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 const auto file = fc.getResult();
                                 if (!file.existsAsFile())
                                     return;
                                 juce::String err;
                                 if (safeThis->processor.loadCustomIr(file, err, slotB))
                                     safeThis->refreshControlStates();
                             });
}

void NAmpAudioProcessorEditor::loadNamDialog()
{
    const auto startDir = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    fileChooser = std::make_unique<juce::FileChooser>("Load Neural Amp Modeler (.nam)", startDir, "*.nam");
    juce::Component::SafePointer<NAmpAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr) return;
                                 const auto file = fc.getResult();
                                 if (!file.existsAsFile()) return;
                                 juce::String err;
                                 if (safeThis->processor.loadNamFile(file, err))
                                     safeThis->refreshControlStates();
                             });
}

void NAmpAudioProcessorEditor::setPedalboardMode(bool showPedals)
{
    showPedalboard = showPedals;
    const bool showAmp = !showPedalboard;

    for (auto& b : ampModelBtns) b.setVisible(showAmp);
    for (juce::Component* c : std::initializer_list<juce::Component*>{
             &brightBtn, &gainSlider, &bassSlider, &midSlider, &trebleSlider, &presenceSlider, &depthSlider, &masterSlider,
             &cabABox, &loadCabABtn, &cabBBox, &loadCabBBtn, &cabBPhaseBtn,
             &cabBlendSlider, &cabAHpfSlider, &cabALpfSlider, &cabBHpfSlider, &cabBLpfSlider, &cabAirSlider, &roomMixSlider, &outputSlider })
        c->setVisible(showAmp);

    for (juce::Component* c : std::initializer_list<juce::Component*>{
             &compOnBtn, &compAmtSlider, &chorusOnBtn, &chorusMixSlider,
             &delayOnBtn, &delayMsSlider, &delayFbSlider, &delayMixSlider })
        c->setVisible(showPedalboard);

    repaint();
}

void NAmpAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kCyan : nbundle::theme::kGold);
}

void NAmpAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();

    const int ampModel = std::clamp(nbundle::dsp::loadInt(apvts, NAmp::params::kAmpModel, 0), 0, NAmp::params::kAmpModelCount - 1);
    for (int i = 0; i < NAmp::params::kAmpModelCount; ++i)
        ampModelBtns[static_cast<size_t>(i)].setToggleState(i == ampModel, juce::dontSendNotification);

    const int osIdx = std::clamp(nbundle::dsp::loadInt(apvts, NAmp::params::kOversampling, 1), 0, NAmp::params::kOsCount - 1);
    osBtn.setButtonText(NAmp::params::kOsNames[static_cast<size_t>(osIdx)]);
    osBtn.setToggleState(osIdx == 1, juce::dontSendNotification);

    const bool cabOn = nbundle::dsp::loadBool(apvts, NAmp::params::kCabOn, true);
    cabOnBtn.setButtonText(cabOn ? "CAB ON" : "CAB OFF");

    const bool odOn = nbundle::dsp::loadBool(apvts, NAmp::params::kOdOn, false);
    odDriveSlider.setEnabled(odOn);
    odToneSlider.setEnabled(odOn);
    odLevelSlider.setEnabled(odOn);

    cabABox.setEnabled(cabOn);
    cabBBox.setEnabled(cabOn);
    loadCabABtn.setEnabled(cabOn);
    loadCabBBtn.setEnabled(cabOn);
    cabBPhaseBtn.setEnabled(cabOn);
    cabBlendSlider.setEnabled(cabOn);
    cabAHpfSlider.setEnabled(cabOn);
    cabALpfSlider.setEnabled(cabOn);
    cabBHpfSlider.setEnabled(cabOn);
    cabBLpfSlider.setEnabled(cabOn);
    cabAirSlider.setEnabled(cabOn);

    const int cabA = std::clamp(nbundle::dsp::loadInt(apvts, NAmp::params::kCabA, 0), 0, NAmp::params::kCabCount - 1);
    const int cabB = std::clamp(nbundle::dsp::loadInt(apvts, NAmp::params::kCabB, 1), 0, NAmp::params::kCabCount - 1);
    if (cabABox.getSelectedId() != cabA + 1)
        cabABox.setSelectedId(cabA + 1, juce::dontSendNotification);
    if (cabBBox.getSelectedId() != cabB + 1)
        cabBBox.setSelectedId(cabB + 1, juce::dontSendNotification);

    const bool custA = processor.getDsp().isCustomIrActive(false);
    const bool custB = processor.getDsp().isCustomIrActive(true);
    loadCabABtn.setToggleState(custA, juce::dontSendNotification);
    loadCabBBtn.setToggleState(custB, juce::dontSendNotification);

    const bool namActive = processor.getDsp().isNamActive();
    namBtn.setToggleState(namActive, juce::dontSendNotification);
    namBtn.setButtonText(namActive ? "NAM ON" : "NAM");

    const bool isB = processor.isSlotBActive();
    slotABtn.setToggleState(!isB, juce::dontSendNotification);
    slotBBtn.setToggleState(isB, juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
    repaint();
}

void NAmpAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    meterBridge.setLevels(currentMeters.inDbL, currentMeters.inDbR,
                          currentMeters.outDbL, currentMeters.outDbR,
                          currentMeters.grDb, true);
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);

    // Hash live parameter values to repaint knob readouts only when values change
    auto& apvts = processor.getState();
    uint64_t h = 1469598103934665603ULL;
    auto mixVal = [&](float v)
    {
        const int64_t q = static_cast<int64_t>(std::llround(v * 100.0f));
        h ^= static_cast<uint64_t>(q);
        h *= 1099511628211ULL;
    };
    for (const char* id : {
             NAmp::params::kPower, NAmp::params::kInput, NAmp::params::kOutput, NAmp::params::kOversampling,
             NAmp::params::kCabOn, NAmp::params::kGateThresh, NAmp::params::kOdOn, NAmp::params::kOdDrive,
             NAmp::params::kOdTone, NAmp::params::kOdLevel, NAmp::params::kAmpModel, NAmp::params::kGain,
             NAmp::params::kBass, NAmp::params::kMid, NAmp::params::kTreble, NAmp::params::kPresence,
             NAmp::params::kDepth, NAmp::params::kMaster, NAmp::params::kBright, NAmp::params::kCabA,
             NAmp::params::kCabB, NAmp::params::kCabBlend, NAmp::params::kCabAHpf, NAmp::params::kCabALpf,
             NAmp::params::kCabBHpf, NAmp::params::kCabBLpf, NAmp::params::kCabAir, NAmp::params::kCabBPhase,
             NAmp::params::kRoomMix })
    {
        mixVal(nbundle::dsp::loadFloat(apvts, id, 0.0f));
    }
    mixVal(currentMeters.gateOpen ? 1.0f : 0.0f);
    mixVal(currentMeters.customCabAActive ? 1.0f : 0.0f);
    mixVal(currentMeters.customCabBActive ? 1.0f : 0.0f);

    if (h != lastReadoutHash)
    {
        lastReadoutHash = h;
        refreshControlStates();
    }
}

void NAmpAudioProcessorEditor::resized()
{
    // Header Bar (y = 0..46)
    powerBtn.setBounds(172, 10, 28, 26);

    prevPresetBtn.setBounds(210, 10, 24, 26);
    presetDisplay.setBounds(238, 9, 304, 28);
    nextPresetBtn.setBounds(546, 10, 24, 26);
    savePresetBtn.setBounds(576, 10, 48, 26);

    slotABtn.setBounds(638, 10, 26, 26);
    copyABBtn.setBounds(666, 10, 22, 26);
    slotBBtn.setBounds(690, 10, 26, 26);

    undoBtn.setBounds(710, 10, 40, 26);
    redoBtn.setBounds(754, 10, 40, 26);

    namBtn.setBounds(800, 10, 52, 26);
    tunerBtn.setBounds(856, 10, 50, 26);
    pedalsBtn.setBounds(910, 10, 54, 26);
    osBtn.setBounds(968, 10, 48, 26);
    cabOnBtn.setBounds(1020, 10, 44, 26);
    scaleBtn.setBounds(1068, 10, 44, 26);

    // Upper OLED & Right-Hand Master MeterBridge
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 1012, 212);
    meterBridge.setBounds(1034, 56, 74, 552);

    auto placeKnob = [](juce::Slider& s, int cx, int cy, int diam)
    {
        s.setBounds(cx - diam / 2, cy - diam / 2, diam, diam);
    };

    // Card 1: PRE-FX (x = 12..250, y = 278..608)
    odOnBtn.setBounds(184, 285, 56, 20);
    placeKnob(inputSlider,      74, 342, 50);
    placeKnob(gateThreshSlider, 188, 342, 50);

    placeKnob(odDriveSlider,    74, 460, 48);
    placeKnob(odToneSlider,     188, 460, 48);
    placeKnob(odLevelSlider,    131, 548, 48);

    // Card 2: AMP HEAD (x = 260..672, y = 278..608)
    {
        const int bx = 272;
        const int by = 308;
        const int bw = 64;
        const int gap = 4;
        for (int i = 0; i < NAmp::params::kAmpModelCount; ++i)
            ampModelBtns[static_cast<size_t>(i)].setBounds(bx + i * (bw + gap), by, bw, 24);
        brightBtn.setBounds(612, by, 48, 24);
    }

    placeKnob(gainSlider,     318, 392, 62);
    placeKnob(bassSlider,     414, 392, 52);
    placeKnob(midSlider,      508, 392, 52);
    placeKnob(trebleSlider,   604, 392, 52);

    placeKnob(presenceSlider, 346, 504, 52);
    placeKnob(depthSlider,    464, 504, 52);
    placeKnob(masterSlider,   586, 504, 62);

    // Card 3: DUAL CABINET IR MIXER (x = 682..1024, y = 278..608)
    cabABox.setBounds(730, 306, 212, 24);
    loadCabABtn.setBounds(948, 306, 64, 24);

    cabBBox.setBounds(730, 336, 162, 24);
    loadCabBBtn.setBounds(898, 336, 58, 24);
    cabBPhaseBtn.setBounds(960, 336, 52, 24);

    placeKnob(cabBlendSlider, 728, 418, 48);
    placeKnob(cabAHpfSlider,  812, 418, 48);
    placeKnob(cabALpfSlider,  896, 418, 48);
    placeKnob(cabAirSlider,   980, 418, 48);

    placeKnob(cabBHpfSlider,  728, 526, 48);
    placeKnob(cabBLpfSlider,  812, 526, 48);
    placeKnob(roomMixSlider,  896, 526, 48);
    placeKnob(outputSlider,   980, 526, 50);

    // Pedalboard View Layout (occupies x=260..1024, y=278..608 when PEDALS active)
    compOnBtn.setBounds(300, 316, 150, 28);
    placeKnob(compAmtSlider, 375, 440, 76);

    chorusOnBtn.setBounds(540, 316, 160, 28);
    placeKnob(chorusMixSlider, 620, 440, 76);

    delayOnBtn.setBounds(780, 316, 200, 28);
    placeKnob(delayMsSlider,  810, 434, 62);
    placeKnob(delayFbSlider,  950, 434, 62);
    placeKnob(delayMixSlider, 880, 536, 62);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NAmpAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header Background (46 px)
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 46);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(45, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 14, 3, 152, 40 }, "nAmp", "TUBE AMP & CABINET");

    // 3 Studio Rack Cards (Amp/Cab view OR Pedalboard view)
    nbundle::drawCard(g, { 12,  278, 238, 330 }, "PRE-FX (GATE + OVERDRIVE)", kEmerald);
    if (showPedalboard)
    {
        nbundle::drawCard(g, { 260, 278, 230, 330 }, "PRE-COMPRESSOR PEDAL", kGold);
        nbundle::drawCard(g, { 500, 278, 240, 330 }, "STEREO ANALOG CHORUS", kSky);
        nbundle::drawCard(g, { 750, 278, 274, 330 }, "STEREO TAPE PING-PONG DELAY", kModAccent);
    }
    else
    {
        nbundle::drawCard(g, { 260, 278, 412, 330 }, "AMP HEAD",                  kGold);
        nbundle::drawCard(g, { 682, 278, 342, 330 }, "DUAL CABINET IR MIXER",     kSky);
    }

    // Subtle divider inside Card 1 between Input/Gate and Overdrive Pedal
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawHorizontalLine(398, 24.0f, 238.0f);
    g.setFont(makeUiFont(8.5f, true));
    g.setColour(kEmerald.withAlpha(0.85f));
    g.drawText("TUBE SCREAMER OVERDRIVE", 24, 402, 214, 13, juce::Justification::centredLeft);

    // Cab A / Cab B row labels inside Card 3
    if (!showPedalboard)
    {
        g.setFont(makeUiFont(9.5f, true));
        g.setColour(kSky);
        g.drawText("CAB A", 690, 306, 36, 24, juce::Justification::centredLeft);
        g.setColour(kModAccent);
        g.drawText("CAB B", 690, 336, 36, 24, juce::Justification::centredLeft);
    }

    auto& apvts = processor.getState();
    const float inputDb    = nbundle::dsp::loadFloat(apvts, NAmp::params::kInput, 0.0f);
    const float gateDb     = nbundle::dsp::loadFloat(apvts, NAmp::params::kGateThresh, -68.0f);
    const float odDrive    = nbundle::dsp::loadFloat(apvts, NAmp::params::kOdDrive, 45.0f);
    const float odTone     = nbundle::dsp::loadFloat(apvts, NAmp::params::kOdTone, 55.0f);
    const float odLevel    = nbundle::dsp::loadFloat(apvts, NAmp::params::kOdLevel, 65.0f);

    const int   ampModel   = std::clamp(nbundle::dsp::loadInt(apvts, NAmp::params::kAmpModel, 0), 0, NAmp::params::kAmpModelCount - 1);
    const float gainVal    = nbundle::dsp::loadFloat(apvts, NAmp::params::kGain, 4.5f);
    const float bassVal    = nbundle::dsp::loadFloat(apvts, NAmp::params::kBass, 5.0f);
    const float midVal     = nbundle::dsp::loadFloat(apvts, NAmp::params::kMid, 5.0f);
    const float trebleVal  = nbundle::dsp::loadFloat(apvts, NAmp::params::kTreble, 5.0f);
    const float presVal    = nbundle::dsp::loadFloat(apvts, NAmp::params::kPresence, 5.0f);
    const float depthVal   = nbundle::dsp::loadFloat(apvts, NAmp::params::kDepth, 5.0f);
    const float masterVal  = nbundle::dsp::loadFloat(apvts, NAmp::params::kMaster, 5.5f);

    const float cabBlend   = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabBlend, 25.0f);
    const float cabAHpf    = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabAHpf, 75.0f);
    const float cabALpf    = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabALpf, 9500.0f);
    const float cabBHpf    = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabBHpf, 80.0f);
    const float cabBLpf    = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabBLpf, 8800.0f);
    const float cabAir     = nbundle::dsp::loadFloat(apvts, NAmp::params::kCabAir, 30.0f);
    const float roomMix    = nbundle::dsp::loadFloat(apvts, NAmp::params::kRoomMix, 18.0f);
    const float outputDb   = nbundle::dsp::loadFloat(apvts, NAmp::params::kOutput, 0.0f);

    // Card 1 Knob Readouts
    nbundle::drawKnobReadout(g, inputSlider,      "INPUT", nbundle::fmtDb(inputDb));
    nbundle::drawKnobReadout(g, gateThreshSlider, "GATE",  gateDb <= -79.5f ? "OFF" : nbundle::fmtDb(gateDb, false));
    nbundle::drawKnobReadout(g, odDriveSlider,    "DRIVE", nbundle::fmtPct(odDrive));
    nbundle::drawKnobReadout(g, odToneSlider,     "TONE",  nbundle::fmtPct(odTone));
    nbundle::drawKnobReadout(g, odLevelSlider,    "LEVEL", nbundle::fmtPct(odLevel));

    // Card 2 & 3 Readouts (Amp/Cab view OR Pedalboard view)
    if (showPedalboard)
    {
        const float compAmt   = nbundle::dsp::loadFloat(apvts, NAmp::params::kCompAmt, 45.0f);
        const float chorusMix = nbundle::dsp::loadFloat(apvts, NAmp::params::kChorusMix, 35.0f);
        const float delayMs   = nbundle::dsp::loadFloat(apvts, NAmp::params::kDelayMs, 340.0f);
        const float delayFb   = nbundle::dsp::loadFloat(apvts, NAmp::params::kDelayFb, 38.0f);
        const float delayMix  = nbundle::dsp::loadFloat(apvts, NAmp::params::kDelayMix, 28.0f);

        nbundle::drawKnobReadout(g, compAmtSlider,   "SUSTAIN",  nbundle::fmtPct(compAmt));
        nbundle::drawKnobReadout(g, chorusMixSlider, "DEPTH",    nbundle::fmtPct(chorusMix));
        nbundle::drawKnobReadout(g, delayMsSlider,   "TIME",     juce::String(juce::roundToInt(delayMs)) + " ms");
        nbundle::drawKnobReadout(g, delayFbSlider,   "FEEDBACK", nbundle::fmtPct(delayFb));
        nbundle::drawKnobReadout(g, delayMixSlider,  "MIX",      nbundle::fmtPct(delayMix));
    }
    else
    {
        // Card 2 Knob Readouts
        nbundle::drawKnobReadout(g, gainSlider,     "GAIN",     fmtAmpDial(gainVal));
        nbundle::drawKnobReadout(g, bassSlider,     "BASS",     fmtAmpDial(bassVal));
        nbundle::drawKnobReadout(g, midSlider,      "MID",      fmtAmpDial(midVal));
        nbundle::drawKnobReadout(g, trebleSlider,   "TREBLE",   fmtAmpDial(trebleVal));
        nbundle::drawKnobReadout(g, presenceSlider, "PRESENCE", fmtAmpDial(presVal));
        nbundle::drawKnobReadout(g, depthSlider,    "DEPTH",    fmtAmpDial(depthVal));
        nbundle::drawKnobReadout(g, masterSlider,   "MASTER",   fmtAmpDial(masterVal));

        // Card 2 Bottom Topology Pill
        {
            const juce::Rectangle<float> pill(272.0f, 566.0f, 388.0f, 28.0f);
            g.setColour(kSurfaceWell);
            g.fillRoundedRectangle(pill, 5.0f);
            g.setColour(kCardBorder);
            g.drawRoundedRectangle(pill, 5.0f, 1.0f);
            g.setFont(makeMonoFont(9.2f, true));
            g.setColour(processor.getDsp().isNamActive() ? kCyan : kGold.withAlpha(0.92f));
            const juce::String sub = processor.getDsp().isNamActive()
                ? ("NEURAL AMP MODELER ACTIVE  /  " + processor.getDsp().getNamModelName())
                : juce::String(NAmp::params::kAmpTopologySubtitles[static_cast<size_t>(ampModel)]);
            g.drawFittedText(sub, pill.toNearestInt().reduced(8, 2), juce::Justification::centred, 1);
        }

        // Card 3 Knob Readouts
        nbundle::drawKnobReadout(g, cabBlendSlider, "BLEND",   nbundle::fmtPct(cabBlend));
        nbundle::drawKnobReadout(g, cabAHpfSlider,  "A HPF",   nbundle::fmtFreq(cabAHpf));
        nbundle::drawKnobReadout(g, cabALpfSlider,  "A LPF",   nbundle::fmtFreq(cabALpf));
        nbundle::drawKnobReadout(g, cabAirSlider,   "MIC AIR", nbundle::fmtPct(cabAir));
        nbundle::drawKnobReadout(g, cabBHpfSlider,  "B HPF",   nbundle::fmtFreq(cabBHpf));
        nbundle::drawKnobReadout(g, cabBLpfSlider,  "B LPF",   nbundle::fmtFreq(cabBLpf));
        nbundle::drawKnobReadout(g, roomMixSlider,  "ROOM",    nbundle::fmtPct(roomMix));
        nbundle::drawKnobReadout(g, outputSlider,   "OUTPUT",  nbundle::fmtDb(outputDb));
    }
}

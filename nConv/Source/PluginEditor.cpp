#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseW = 1000;
constexpr int kBaseH = 560;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };
} // namespace

//==============================================================================
// NConvOledDisplay
//==============================================================================
NConvOledDisplay::NConvOledDisplay(NConvAudioProcessor& proc)
    : processor(proc)
{
}

void NConvOledDisplay::updateData(const NConv::MeterSnapshot& meters)
{
    latestMeters = meters;
    irWaveform = processor.getDsp().getIrWaveform();
    repaint();
}

bool NConvOledDisplay::isSupportedAudioFile(const juce::String& path)
{
    const auto ext = juce::File(path).getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aiff" || ext == ".aif";
}

bool NConvOledDisplay::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isSupportedAudioFile(f))
            return true;
    return false;
}

void NConvOledDisplay::fileDragEnter(const juce::StringArray&, int, int)
{
    isFileDragOver = true;
    repaint();
}

void NConvOledDisplay::fileDragExit(const juce::StringArray&)
{
    isFileDragOver = false;
    repaint();
}

void NConvOledDisplay::filesDropped(const juce::StringArray& files, int, int)
{
    isFileDragOver = false;
    const bool targetSlotB = juce::ModifierKeys::getCurrentModifiers().isShiftDown();
    for (const auto& path : files)
    {
        if (isSupportedAudioFile(path))
        {
            juce::String err;
            if (processor.loadCustomIr(juce::File(path), err, targetSlotB))
            {
                if (onIrDropped)
                    onIrDropped();
            }
            break;
        }
    }
    repaint();
}

juce::Rectangle<float> NConvOledDisplay::getWaveBox() const noexcept
{
    const auto bounds = getLocalBounds().toFloat();
    const auto plotArea = juce::Rectangle<float>(12.0f, 38.0f, bounds.getWidth() - 24.0f, bounds.getHeight() - 48.0f);
    const float waveW = plotArea.getWidth() * 0.62f;
    const auto waveZone = juce::Rectangle<float>(plotArea.getX(), plotArea.getY(), waveW, plotArea.getHeight());
    return waveZone.withTrimmedTop(18.0f).withTrimmedBottom(14.0f);
}

juce::Rectangle<float> NConvOledDisplay::getIrPlotBox(float effectivePreDelayMs) const noexcept
{
    const auto wfBox = getWaveBox();
    const float totalSpanMs = std::max(50.0f, latestMeters.irLengthMs + effectivePreDelayMs);
    const float pdFrac = std::clamp(effectivePreDelayMs / totalSpanMs, 0.0f, 0.35f);
    const float pdW = wfBox.getWidth() * pdFrac;
    return wfBox.withTrimmedLeft(pdW + 2.0f).reduced(2.0f, 4.0f);
}

juce::Rectangle<float> NConvOledDisplay::getEqBox() const noexcept
{
    const auto bounds = getLocalBounds().toFloat();
    const auto plotArea = juce::Rectangle<float>(12.0f, 38.0f, bounds.getWidth() - 24.0f, bounds.getHeight() - 48.0f);
    const float waveW = plotArea.getWidth() * 0.62f;
    const auto eqZone = juce::Rectangle<float>(plotArea.getX() + waveW + 14.0f, plotArea.getY(),
                                               plotArea.getWidth() - waveW - 14.0f, plotArea.getHeight());
    return eqZone.withTrimmedTop(18.0f).withTrimmedBottom(14.0f);
}

float NConvOledDisplay::freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::log10(std::clamp(freqHz, 20.0f, 20000.0f) / 20.0f) / 3.0f;
    return plot.getX() + norm * plot.getWidth();
}

float NConvOledDisplay::xToFreq(float x, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return 20.0f * std::pow(1000.0f, norm);
}

float NConvOledDisplay::dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept
{
    const float norm = std::clamp((db - minDb) / (maxDb - minDb), 0.0f, 1.0f);
    return plot.getBottom() - norm * plot.getHeight();
}

float NConvOledDisplay::yToDb(float y, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept
{
    const float norm = std::clamp((plot.getBottom() - y) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);
    return minDb + norm * (maxDb - minDb);
}

void NConvOledDisplay::ensureEqModelCurrent() const noexcept
{
    auto& apvts = processor.getState();
    const float hpf    = nbundle::dsp::loadFloat(apvts, NConv::params::kHpf, 60.0f);
    const float eqLow  = nbundle::dsp::loadFloat(apvts, NConv::params::kEqLowGain, 0.0f);
    const float eqMid  = nbundle::dsp::loadFloat(apvts, NConv::params::kEqMidGain, 0.0f);
    const float eqHigh = nbundle::dsp::loadFloat(apvts, NConv::params::kEqHighGain, 0.0f);
    const float lpf    = nbundle::dsp::loadFloat(apvts, NConv::params::kLpf, 14000.0f);
    const double curSr = processor.getActiveSampleRate();

    if (std::abs(hpf - cachedHpfHz) > 0.05f
        || std::abs(lpf - cachedLpfHz) > 0.05f
        || std::abs(eqLow - cachedEqLow) > 0.01f
        || std::abs(eqMid - cachedEqMid) > 0.01f
        || std::abs(eqHigh - cachedEqHigh) > 0.01f
        || std::abs(curSr - cachedSr) > 1.0)
    {
        cachedEqModel.configure(curSr, hpf, lpf, eqLow, eqMid, eqHigh);
        cachedHpfHz = hpf;
        cachedLpfHz = lpf;
        cachedEqLow = eqLow;
        cachedEqMid = eqMid;
        cachedEqHigh = eqHigh;
        cachedSr = curSr;
    }
}

const char* NConvOledDisplay::paramIdForHandle(int handle) noexcept
{
    switch (handle)
    {
        case 1: return NConv::params::kHpf;
        case 2: return NConv::params::kLpf;
        case 3: return NConv::params::kIrStart;
        case 4: return NConv::params::kIrTrim;
        case 5: return NConv::params::kEqLowGain;
        case 6: return NConv::params::kEqMidGain;
        case 7: return NConv::params::kEqHighGain;
        default: return nullptr;
    }
}

int NConvOledDisplay::hitTestEqHandle(juce::Point<float> pos, bool requireProximity) const noexcept
{
    const auto eqBox = getEqBox();
    if (!eqBox.expanded(12.0f).contains(pos))
        return 0;

    ensureEqModelCurrent();
    const float hpf    = cachedHpfHz;
    const float eqLow  = cachedEqLow;
    const float eqMid  = cachedEqMid;
    const float eqHigh = cachedEqHigh;
    const float lpf    = cachedLpfHz;

    auto curvePt = [&](float freq) -> juce::Point<float>
    {
        const double mag = cachedEqModel.magnitudeAt(freq);
        const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
        return { freqToX(freq, eqBox), dbToY(db, eqBox, kEqMinDb, kEqMaxDb) };
    };

    const std::array<std::pair<int, juce::Point<float>>, 5> nodes {{
        { 1, curvePt(hpf) },
        { 5, { freqToX(static_cast<float>(NConv::params::kEqLowFreqHz), eqBox),  dbToY(eqLow,  eqBox, kEqMinDb, kEqMaxDb) } },
        { 6, { freqToX(static_cast<float>(NConv::params::kEqMidFreqHz), eqBox),  dbToY(eqMid,  eqBox, kEqMinDb, kEqMaxDb) } },
        { 7, { freqToX(static_cast<float>(NConv::params::kEqHighFreqHz), eqBox), dbToY(eqHigh, eqBox, kEqMinDb, kEqMaxDb) } },
        { 2, curvePt(lpf) }
    }};

    int bestId = 0;
    float bestDist = requireProximity ? 14.0f : 1.0e9f;
    for (const auto& [id, pt] : nodes)
    {
        const float d = pos.getDistanceFrom(pt);
        if (d < bestDist)
        {
            bestDist = d;
            bestId = id;
        }
    }
    return bestId;
}

void NConvOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    auto& apvts = processor.getState();
    const auto pos = e.position;
    int newHover = 0;

    // Check Waveform Start / End Trim handles
    const auto irPlot = getIrPlotBox(latestMeters.effectivePreDelayMs);
    if (irPlot.expanded(10.0f, 6.0f).contains(pos))
    {
        const float irStart = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStart, 0.0f);
        const float irTrim  = nbundle::dsp::loadFloat(apvts, NConv::params::kIrTrim, 100.0f);
        const float startX  = irPlot.getX() + (irStart * 0.01f) * irPlot.getWidth();
        const float endX    = irPlot.getX() + (irTrim  * 0.01f) * irPlot.getWidth();
        const float dStart  = std::abs(pos.x - startX);
        const float dEnd    = std::abs(pos.x - endX);
        if (dStart < 12.0f || dEnd < 12.0f)
            newHover = (dStart <= dEnd) ? 3 : 4;
    }

    // Check EQ HPF / Low / Mid / High / LPF handles
    if (newHover == 0)
        newHover = hitTestEqHandle(pos, true);

    if (newHover != hoverHandle)
    {
        hoverHandle = newHover;
        if (hoverHandle >= 5 && hoverHandle <= 7)
            setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        else if (hoverHandle != 0)
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        else
            setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void NConvOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (hoverHandle != 0 && activeHandle == 0)
    {
        hoverHandle = 0;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void NConvOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    auto& apvts = processor.getState();
    const auto pos = e.position;

    auto beginHandle = [&](int handleId)
    {
        activeHandle = handleId;
        if (const char* pid = paramIdForHandle(handleId))
        {
            activeParam = apvts.getParameter(pid);
            if (activeParam != nullptr)
                activeParam->beginChangeGesture();
        }
    };

    // Waveform Start / End Trim handles
    const auto irPlot = getIrPlotBox(latestMeters.effectivePreDelayMs);
    if (irPlot.expanded(10.0f, 6.0f).contains(pos))
    {
        const float irStart = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStart, 0.0f);
        const float irTrim  = nbundle::dsp::loadFloat(apvts, NConv::params::kIrTrim, 100.0f);
        const float startX  = irPlot.getX() + (irStart * 0.01f) * irPlot.getWidth();
        const float endX    = irPlot.getX() + (irTrim  * 0.01f) * irPlot.getWidth();
        const float dStart  = std::abs(pos.x - startX);
        const float dEnd    = std::abs(pos.x - endX);
        beginHandle((dStart <= dEnd) ? 3 : 4);
        mouseDrag(e);
        return;
    }

    // EQ HPF / Low / Mid / High / LPF handles
    const int eqHit = hitTestEqHandle(pos, false);
    if (eqHit != 0)
    {
        beginHandle(eqHit);
        mouseDrag(e);
    }
}

void NConvOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (activeHandle == 0 || activeParam == nullptr)
        return;

    auto& apvts = processor.getState();
    float plainVal = 0.0f;
    if (activeHandle == 1 || activeHandle == 2)
    {
        const auto eqBox = getEqBox();
        const float freq = xToFreq(e.position.x, eqBox);
        plainVal = (activeHandle == 1) ? std::clamp(freq, 20.0f, 800.0f)
                                       : std::clamp(freq, 1000.0f, 20000.0f);
    }
    else if (activeHandle >= 5 && activeHandle <= 7)
    {
        const auto eqBox = getEqBox();
        plainVal = std::clamp(yToDb(e.position.y, eqBox, kEqMinDb, kEqMaxDb), -12.0f, 12.0f);
    }
    else if (activeHandle == 3 || activeHandle == 4)
    {
        const auto irPlot = getIrPlotBox(latestMeters.effectivePreDelayMs);
        const float normPct = std::clamp((e.position.x - irPlot.getX()) / std::max(1.0f, irPlot.getWidth()), 0.0f, 1.0f) * 100.0f;
        if (activeHandle == 3)
        {
            const float curTrim = nbundle::dsp::loadFloat(apvts, NConv::params::kIrTrim, 100.0f);
            const float maxStart = std::min(50.0f, std::max(0.0f, curTrim - 5.0f));
            plainVal = std::clamp(normPct, 0.0f, maxStart);
        }
        else
        {
            const float curStart = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStart, 0.0f);
            const float minTrim = std::max(10.0f, curStart + 5.0f);
            plainVal = std::clamp(normPct, minTrim, 100.0f);
        }
    }
    activeParam->setValueNotifyingHost(activeParam->convertTo0to1(plainVal));
    repaint();
}

void NConvOledDisplay::mouseUp(const juce::MouseEvent&)
{
    if (activeParam != nullptr)
    {
        activeParam->endChangeGesture();
        activeParam = nullptr;
    }
    activeHandle = 0;
}

void NConvOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto& apvts = processor.getState();
    auto resetParam = [&](const char* pid, float plainDef)
    {
        if (auto* p = apvts.getParameter(pid))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(plainDef));
            p->endChangeGesture();
        }
    };

    const int eqHit = hitTestEqHandle(e.position, true);
    if (eqHit == 1)      resetParam(NConv::params::kHpf, 60.0f);
    else if (eqHit == 2) resetParam(NConv::params::kLpf, 14000.0f);
    else if (eqHit == 5) resetParam(NConv::params::kEqLowGain, 0.0f);
    else if (eqHit == 6) resetParam(NConv::params::kEqMidGain, 0.0f);
    else if (eqHit == 7) resetParam(NConv::params::kEqHighGain, 0.0f);
    else
    {
        const auto irPlot = getIrPlotBox(latestMeters.effectivePreDelayMs);
        if (irPlot.expanded(10.0f, 6.0f).contains(e.position))
        {
            const float irStart = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStart, 0.0f);
            const float irTrim  = nbundle::dsp::loadFloat(apvts, NConv::params::kIrTrim, 100.0f);
            const float startX  = irPlot.getX() + (irStart * 0.01f) * irPlot.getWidth();
            const float endX    = irPlot.getX() + (irTrim  * 0.01f) * irPlot.getWidth();
            if (std::abs(e.position.x - startX) < 12.0f)
                resetParam(NConv::params::kIrStart, 0.0f);
            else if (std::abs(e.position.x - endX) < 12.0f)
                resetParam(NConv::params::kIrTrim, 100.0f);
        }
    }
    repaint();
}

void NConvOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED panel
    drawOledFrame(g, bounds, isFileDragOver ? kGold : kGold, 7.0f);
    if (isFileDragOver)
    {
        g.setColour(kGold);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 2.0f);
    }
    ensureEqModelCurrent();

    auto& apvts = processor.getState();
    const int   irBank       = nbundle::dsp::loadInt  (apvts, NConv::params::kIrBank, 1);
    const int   irBankB      = nbundle::dsp::loadInt  (apvts, NConv::params::kIrBankB, 2);
    const float irBlend      = nbundle::dsp::loadFloat(apvts, NConv::params::kIrBlend, 0.0f);
    const bool  irAutoNorm   = nbundle::dsp::loadBool (apvts, NConv::params::kIrAutoNorm, false);
    const bool  preDelaySync = nbundle::dsp::loadBool (apvts, NConv::params::kPreDelaySync, false);
    const int   preDelayDiv  = std::clamp(nbundle::dsp::loadInt(apvts, NConv::params::kPreDelayDiv, 3),
                                          0, NConv::params::kPreDelayDivCount - 1);
    const float irStart      = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStart, 0.0f);
    const float irTrim       = nbundle::dsp::loadFloat(apvts, NConv::params::kIrTrim, 100.0f);
    const float irAttack     = nbundle::dsp::loadFloat(apvts, NConv::params::kIrAttack, 0.0f);
    const float irStretch    = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStretch, 1.0f);
    const float decay        = nbundle::dsp::loadFloat(apvts, NConv::params::kDecay, 100.0f);
    const bool  reverseIr    = nbundle::dsp::loadBool (apvts, NConv::params::kReverse, false);
    const float hpfHz        = nbundle::dsp::loadFloat(apvts, NConv::params::kHpf, 60.0f);
    const float eqLowDb      = nbundle::dsp::loadFloat(apvts, NConv::params::kEqLowGain, 0.0f);
    const float eqMidDb      = nbundle::dsp::loadFloat(apvts, NConv::params::kEqMidGain, 0.0f);
    const float eqHighDb     = nbundle::dsp::loadFloat(apvts, NConv::params::kEqHighGain, 0.0f);
    const float lpfHz        = nbundle::dsp::loadFloat(apvts, NConv::params::kLpf, 14000.0f);
    const float widthPct     = nbundle::dsp::loadFloat(apvts, NConv::params::kWidth, 100.0f);
    const bool  killDry      = nbundle::dsp::loadBool (apvts, NConv::params::kKillDry, false);

    const float effPreDelayMs = latestMeters.effectivePreDelayMs;

    // Top OLED status strip (y = 8..30)
    auto formatCustomName = [&](bool slotB) -> juce::String
    {
        auto n = processor.getDsp().getCustomIrName(slotB).toUpperCase();
        const int cnt = processor.getDsp().getCustomIrFolderCount(slotB);
        const int idx = processor.getDsp().getCustomIrFolderIndex(slotB);
        if (cnt > 1 && idx >= 0)
            n += " [" + juce::String(idx + 1) + "/" + juce::String(cnt) + "]";
        return n;
    };

    const auto nameA = latestMeters.customIrActive
        ? formatCustomName(false)
        : juce::String(NConv::params::kIrBankShortNames[static_cast<size_t>(std::clamp(irBank, 0, NConv::params::kIrBankCount - 1))]);
    const auto nameB = latestMeters.customIrBActive
        ? formatCustomName(true)
        : juce::String(NConv::params::kIrBankShortNames[static_cast<size_t>(std::clamp(irBankB, 0, NConv::params::kIrBankCount - 1))]);

    const juce::String irTitle = (irBlend > 0.5f)
        ? ("IR A+B: " + nameA + " + " + nameB + " (" + nbundle::fmtPct(irBlend) + ")")
        : (latestMeters.customIrActive ? ("CUSTOM IR: " + nameA) : ("IR BANK: " + nameA));

    g.setFont(makeMonoFont(9.5f, true));
    g.setColour((latestMeters.customIrActive || latestMeters.customIrBActive) ? kCyan : kGold);
    g.drawFittedText(irTitle, 14, 9, 340, 18, juce::Justification::centredLeft, 1);

    const juce::String dot = juce::String::fromUTF8("  \xe2\x80\xa2  ");
    const juce::String metaText = "LEN: " + nbundle::fmtMs(latestMeters.irLengthMs)
                                + (irAutoNorm ? (dot + "LUFS NORM") : "")
                                + (latestMeters.trueStereoActive ? (dot + "4CH TRUE STEREO") : "")
                                + (std::abs(irStretch - 1.0f) > 0.01f ? (dot + juce::String(irStretch, 2) + "x") : "")
                                + (reverseIr ? (dot + "REV") : "")
                                + (killDry ? (dot + "KILL DRY") : "");
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.setColour(latestMeters.trueStereoActive ? kEmerald : kTextMuted);
    g.drawFittedText(metaText, 358, 9, 252, 18, juce::Justification::centred, 1);

    const juce::String preStr = preDelaySync
        ? (juce::String(NConv::params::kPreDelayDivNames[static_cast<size_t>(preDelayDiv)]) + " (" + nbundle::fmtMs(effPreDelayMs) + ")")
        : nbundle::fmtMs(effPreDelayMs);
    const juce::String rightMeta = "PRE: " + preStr
                                 + dot + "WIDTH: " + nbundle::fmtPct(widthPct);
    g.setColour(kTextMuted);
    g.drawText(rightMeta, static_cast<int>(bounds.getWidth()) - 275, 9, 262, 18, juce::Justification::centredRight);

    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawHorizontalLine(32, 12.0f, bounds.getWidth() - 12.0f);

    const auto plotArea = juce::Rectangle<float>(12.0f, 38.0f, bounds.getWidth() - 24.0f, bounds.getHeight() - 48.0f);
    const float waveW = plotArea.getWidth() * 0.62f;
    const auto waveZone = juce::Rectangle<float>(plotArea.getX(), plotArea.getY(), waveW, plotArea.getHeight());
    const auto eqZone   = juce::Rectangle<float>(waveZone.getRight() + 14.0f, plotArea.getY(),
                                                 plotArea.getWidth() - waveW - 14.0f, plotArea.getHeight());

    //--------------------------------------------------------------------------
    // ZONE 1: Impulse Response Waveform & Interactive Start/End Trim + Attack
    //--------------------------------------------------------------------------
    {
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("IMPULSE RESPONSE ENVELOPE  (DRAG TRIM / DROP WAV)", waveZone.getX(), waveZone.getY(), 310.0f, 14.0f, juce::Justification::centredLeft);

        g.setColour(kGold.withAlpha(0.85f));
        g.drawText("ATK " + nbundle::fmtMs(irAttack) + dot + "DECAY " + nbundle::fmtPct(decay),
                   waveZone.getRight() - 180.0f, waveZone.getY(), 180.0f, 14.0f, juce::Justification::centredRight);

        const auto wfBox = getWaveBox();
        g.setColour(kCardBg.withAlpha(0.45f));
        g.fillRoundedRectangle(wfBox, 4.0f);
        g.setColour(kCardBorder.withAlpha(0.65f));
        g.drawRoundedRectangle(wfBox, 4.0f, 1.0f);

        // Centerline & grid
        const float midY = wfBox.getCentreY();
        g.setColour(kCardBorder.withAlpha(0.45f));
        g.drawHorizontalLine(juce::roundToInt(midY), wfBox.getX() + 2.0f, wfBox.getRight() - 2.0f);
        for (int q = 1; q < 4; ++q)
        {
            const float gx = wfBox.getX() + wfBox.getWidth() * (static_cast<float>(q) * 0.25f);
            g.drawVerticalLine(juce::roundToInt(gx), wfBox.getY() + 2.0f, wfBox.getBottom() - 2.0f);
        }

        // Pre-delay gap indicator
        const float totalSpanMs = std::max(50.0f, latestMeters.irLengthMs + effPreDelayMs);
        const float pdFrac = std::clamp(effPreDelayMs / totalSpanMs, 0.0f, 0.35f);
        const float pdW = wfBox.getWidth() * pdFrac;
        if (pdW > 2.0f)
        {
            g.setColour(kCyan.withAlpha(0.14f));
            g.fillRect(wfBox.getX() + 1.0f, wfBox.getY() + 1.0f, pdW, wfBox.getHeight() - 2.0f);
            g.setColour(kCyan.withAlpha(0.65f));
            g.drawVerticalLine(juce::roundToInt(wfBox.getX() + pdW), wfBox.getY() + 2.0f, wfBox.getBottom() - 2.0f);
        }

        // Mirrored IR envelope polygon
        const auto irPlot = getIrPlotBox(effPreDelayMs);
        const int numPts = static_cast<int>(irWaveform.size());
        const float startX = irPlot.getX() + (irStart * 0.01f) * irPlot.getWidth();
        const float endX   = irPlot.getX() + (irTrim  * 0.01f) * irPlot.getWidth();

        if (numPts > 2 && irPlot.getWidth() > 4.0f)
        {
            juce::Path fillPath;
            juce::Path topLine;
            const float halfH = irPlot.getHeight() * 0.5f;
            const float cy = irPlot.getCentreY();

            for (int i = 0; i < numPts; ++i)
            {
                const float x = irPlot.getX() + (static_cast<float>(i) / static_cast<float>(numPts - 1)) * irPlot.getWidth();
                const float amp = std::clamp(irWaveform[static_cast<size_t>(i)], 0.0f, 1.0f);
                const float yTop = cy - amp * halfH;
                if (i == 0)
                {
                    fillPath.startNewSubPath(x, yTop);
                    topLine.startNewSubPath(x, yTop);
                }
                else
                {
                    fillPath.lineTo(x, yTop);
                    topLine.lineTo(x, yTop);
                }
            }
            for (int i = numPts - 1; i >= 0; --i)
            {
                const float x = irPlot.getX() + (static_cast<float>(i) / static_cast<float>(numPts - 1)) * irPlot.getWidth();
                const float amp = std::clamp(irWaveform[static_cast<size_t>(i)], 0.0f, 1.0f);
                const float yBot = cy + amp * halfH;
                fillPath.lineTo(x, yBot);
            }
            fillPath.closeSubPath();

            const juce::Colour irCol = latestMeters.customIrActive ? kCyan : (reverseIr ? kModAccent : kGold);
            g.setGradientFill(juce::ColourGradient(irCol.withAlpha(0.36f), irPlot.getX(), irPlot.getY(),
                                                   irCol.withAlpha(0.08f), irPlot.getX(), irPlot.getBottom(), false));
            g.fillPath(fillPath);

            g.setColour(irCol.withAlpha(0.90f));
            g.strokePath(topLine, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Shade trimmed-out regions outside [startX, endX]
            if (startX > irPlot.getX() + 1.0f)
            {
                g.setColour(kBgObsidian.withAlpha(0.62f));
                g.fillRect(irPlot.getX(), wfBox.getY() + 1.0f, startX - irPlot.getX(), wfBox.getHeight() - 2.0f);
            }
            if (endX < irPlot.getRight() - 1.0f)
            {
                g.setColour(kBgObsidian.withAlpha(0.62f));
                g.fillRect(endX, wfBox.getY() + 1.0f, irPlot.getRight() - endX, wfBox.getHeight() - 2.0f);
            }

            // Attack Fade-In curve preview
            if (irAttack > 0.5f && latestMeters.irLengthMs > 1.0f)
            {
                const float activeW = std::max(4.0f, endX - startX);
                const float attW = std::min(activeW * 0.5f, activeW * (irAttack / std::max(10.0f, latestMeters.irLengthMs)));
                juce::Path attPath;
                attPath.startNewSubPath(startX, irPlot.getBottom());
                for (int s = 1; s <= 16; ++s)
                {
                    const float t = static_cast<float>(s) / 16.0f;
                    const float gain = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * t);
                    attPath.lineTo(startX + t * attW, irPlot.getBottom() - gain * irPlot.getHeight());
                }
                g.setColour(kEmerald.withAlpha(0.85f));
                g.strokePath(attPath, juce::PathStrokeType(1.5f));
            }

            // Draggable Start Trim & End Trim vertical handles
            auto drawTrimHandle = [&](float hx, juce::Colour col, bool active, bool isStart)
            {
                g.setColour(col.withAlpha(active ? 1.0f : 0.78f));
                g.drawVerticalLine(juce::roundToInt(hx), wfBox.getY() + 2.0f, wfBox.getBottom() - 2.0f);

                juce::Path tab;
                const float ty = wfBox.getY() + 2.0f;
                const float dir = isStart ? 1.0f : -1.0f;
                tab.startNewSubPath(hx, ty);
                tab.lineTo(hx + dir * 7.0f, ty);
                tab.lineTo(hx, ty + 8.0f);
                tab.closeSubPath();
                g.fillPath(tab);
            };

            drawTrimHandle(startX, kEmerald, hoverHandle == 3 || activeHandle == 3, true);
            drawTrimHandle(endX,   kGold,    hoverHandle == 4 || activeHandle == 4, false);

            // ER / Late Split marker on IR waveform
            const float erSplitMs = nbundle::dsp::loadFloat(apvts, NConv::params::kErSplitMs, 55.0f);
            const float erGainDb  = nbundle::dsp::loadFloat(apvts, NConv::params::kErGainDb, 0.0f);
            const float lateGainDb = nbundle::dsp::loadFloat(apvts, NConv::params::kLateGainDb, 0.0f);
            if (latestMeters.irLengthMs > 15.0f && (std::abs(erGainDb) > 0.05f || std::abs(lateGainDb) > 0.05f || std::abs(erSplitMs - 55.0f) > 0.5f))
            {
                const float erFrac = std::clamp(erSplitMs / std::max(50.0f, latestMeters.irLengthMs), 0.02f, 0.90f);
                const float erX = irPlot.getX() + erFrac * irPlot.getWidth();
                g.setColour(kCyan.withAlpha(0.75f));
                g.drawVerticalLine(juce::roundToInt(erX), wfBox.getY() + 12.0f, wfBox.getBottom() - 2.0f);
                g.setFont(makeMonoFont(8.0f, true));
                g.drawText("ER " + juce::String(juce::roundToInt(erSplitMs)) + "ms",
                           juce::roundToInt(erX + 3.0f), juce::roundToInt(wfBox.getY() + 12.0f), 58, 10, juce::Justification::centredLeft);
            }
        }

        // Bottom time scale labels
        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(kTextDim);
        g.drawText("0 ms", wfBox.getX(), wfBox.getBottom() + 2.0f, 50.0f, 11.0f, juce::Justification::centredLeft);
        g.drawText(nbundle::fmtMs(totalSpanMs * 0.5), wfBox.getCentreX() - 35.0f, wfBox.getBottom() + 2.0f, 70.0f, 11.0f, juce::Justification::centred);
        g.drawText(nbundle::fmtMs(totalSpanMs), wfBox.getRight() - 60.0f, wfBox.getBottom() + 2.0f, 60.0f, 11.0f, juce::Justification::centredRight);
    }

    //--------------------------------------------------------------------------
    // ZONE 2: Interactive 3-Band Tail EQ Curve (HPF / Low / Mid / High / LPF)
    //--------------------------------------------------------------------------
    {
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("TAIL EQ (DRAG / DBL-CLICK)", eqZone.getX(), eqZone.getY(), 170.0f, 14.0f, juce::Justification::centredLeft);

        g.setColour(kEmerald.withAlpha(0.90f));
        g.drawText(nbundle::fmtFreq(hpfHz) + " - " + nbundle::fmtFreq(lpfHz),
                   eqZone.getRight() - 130.0f, eqZone.getY(), 130.0f, 14.0f, juce::Justification::centredRight);

        const auto eqBox = getEqBox();
        g.setColour(kCardBg.withAlpha(0.45f));
        g.fillRoundedRectangle(eqBox, 4.0f);
        g.setColour(kCardBorder.withAlpha(0.65f));
        g.drawRoundedRectangle(eqBox, 4.0f, 1.0f);

        // +12 / 0 / -12 dB reference lines & log freq grid
        for (float gdb : { 12.0f, 0.0f, -12.0f })
        {
            const float gy = dbToY(gdb, eqBox, kEqMinDb, kEqMaxDb);
            g.setColour(kCardBorder.withAlpha(gdb == 0.0f ? 0.65f : 0.30f));
            g.drawHorizontalLine(juce::roundToInt(gy), eqBox.getX() + 2.0f, eqBox.getRight() - 2.0f);
        }
        g.setColour(kCardBorder.withAlpha(0.45f));
        for (float gf : { 100.0f, 1000.0f, 10000.0f })
        {
            const float gx = freqToX(gf, eqBox);
            g.drawVerticalLine(juce::roundToInt(gx), eqBox.getY() + 2.0f, eqBox.getBottom() - 2.0f);
        }

        const float y0 = dbToY(0.0f, eqBox, kEqMinDb, kEqMaxDb);

        juce::Path eqPath;
        juce::Path eqFill;
        constexpr int nPts = 96;
        for (int i = 0; i < nPts; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(nPts - 1);
            const float freq = 20.0f * std::pow(1000.0f, norm);
            const double mag = cachedEqModel.magnitudeAt(freq);
            const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
            const float px = eqBox.getX() + norm * eqBox.getWidth();
            const float py = dbToY(db, eqBox, kEqMinDb, kEqMaxDb);
            if (i == 0)
            {
                eqPath.startNewSubPath(px, py);
                eqFill.startNewSubPath(px, y0);
                eqFill.lineTo(px, py);
            }
            else
            {
                eqPath.lineTo(px, py);
                eqFill.lineTo(px, py);
            }
        }
        eqFill.lineTo(eqBox.getRight(), y0);
        eqFill.closeSubPath();

        g.setColour(kSky.withAlpha(0.16f));
        g.fillPath(eqFill);
        drawGlowingPath(g, eqPath, kSky, 1.8f, 0.22f);

        auto drawNodeAt = [&](float cx, float cy, juce::Colour col, bool active)
        {
            const float r = active ? 5.4f : 4.0f;
            g.setColour(col.withAlpha(active ? 0.38f : 0.25f));
            g.fillEllipse(cx - r * 1.6f, cy - r * 1.6f, r * 3.2f, r * 3.2f);
            g.setColour(col);
            g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
        };

        auto curveY = [&](float freq) -> float
        {
            const double mag = cachedEqModel.magnitudeAt(freq);
            const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
            return dbToY(db, eqBox, kEqMinDb, kEqMaxDb);
        };

        const float hpfX  = freqToX(hpfHz, eqBox);
        const float hpfY  = curveY(hpfHz);
        const float lowX  = freqToX(static_cast<float>(NConv::params::kEqLowFreqHz), eqBox);
        const float lowY  = dbToY(eqLowDb, eqBox, kEqMinDb, kEqMaxDb);
        const float midX  = freqToX(static_cast<float>(NConv::params::kEqMidFreqHz), eqBox);
        const float midY  = dbToY(eqMidDb, eqBox, kEqMinDb, kEqMaxDb);
        const float highX = freqToX(static_cast<float>(NConv::params::kEqHighFreqHz), eqBox);
        const float highY = dbToY(eqHighDb, eqBox, kEqMinDb, kEqMaxDb);
        const float lpfX  = freqToX(lpfHz, eqBox);
        const float lpfY  = curveY(lpfHz);

        drawNodeAt(hpfX,  hpfY,  kEmerald,   hoverHandle == 1 || activeHandle == 1);
        drawNodeAt(lowX,  lowY,  kCoral,     hoverHandle == 5 || activeHandle == 5);
        drawNodeAt(midX,  midY,  kSky,       hoverHandle == 6 || activeHandle == 6);
        drawNodeAt(highX, highY, kModAccent, hoverHandle == 7 || activeHandle == 7);
        drawNodeAt(lpfX,  lpfY,  kGold,      hoverHandle == 2 || activeHandle == 2);

        // Hover / Active Tooltip Pill
        const int tipHandle = (activeHandle == 1 || activeHandle == 2 || (activeHandle >= 5 && activeHandle <= 7))
                            ? activeHandle
                            : ((hoverHandle == 1 || hoverHandle == 2 || (hoverHandle >= 5 && hoverHandle <= 7)) ? hoverHandle : 0);
        if (tipHandle != 0)
        {
            juce::String tipText;
            juce::Colour tipCol = kGold;
            float nx = eqBox.getCentreX(), ny = eqBox.getCentreY();
            if (tipHandle == 1)      { tipText = "HPF  " + nbundle::fmtFreq(hpfHz); tipCol = kEmerald; nx = hpfX; ny = hpfY; }
            else if (tipHandle == 2) { tipText = "LPF  " + nbundle::fmtFreq(lpfHz); tipCol = kGold; nx = lpfX; ny = lpfY; }
            else if (tipHandle == 5) { tipText = "LOW 220 Hz  " + nbundle::fmtDb(eqLowDb); tipCol = kCoral; nx = lowX; ny = lowY; }
            else if (tipHandle == 6) { tipText = "MID 1.2 kHz  " + nbundle::fmtDb(eqMidDb); tipCol = kSky; nx = midX; ny = midY; }
            else if (tipHandle == 7) { tipText = "HIGH 4.5 kHz  " + nbundle::fmtDb(eqHighDb); tipCol = kModAccent; nx = highX; ny = highY; }

            const float pillW = 114.0f;
            const float pillH = 18.0f;
            const float px = std::clamp(nx - pillW * 0.5f, eqBox.getX() + 4.0f, eqBox.getRight() - pillW - 4.0f);
            const float py = (ny - pillH - 9.0f >= eqBox.getY() + 3.0f) ? (ny - pillH - 9.0f) : (ny + 9.0f);
            const juce::Rectangle<float> pill(px, py, pillW, pillH);

            g.setColour(kBgObsidian.withAlpha(0.92f));
            g.fillRoundedRectangle(pill, 4.0f);
            g.setColour(tipCol.withAlpha(0.85f));
            g.drawRoundedRectangle(pill, 4.0f, 1.0f);
            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            g.setColour(kTextMain);
            g.drawFittedText(tipText, pill.toNearestInt().reduced(4, 1), juce::Justification::centred, 1);
        }

        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(kTextDim);
        g.drawText("20 Hz", eqBox.getX(), eqBox.getBottom() + 2.0f, 45.0f, 11.0f, juce::Justification::centredLeft);
        g.drawText("1 kHz", freqToX(1000.0f, eqBox) - 22.0f, eqBox.getBottom() + 2.0f, 44.0f, 11.0f, juce::Justification::centred);
        g.drawText("20 kHz", eqBox.getRight() - 48.0f, eqBox.getBottom() + 2.0f, 48.0f, 11.0f, juce::Justification::centredRight);
    }

    // Drag-and-Drop Overlay
    if (isFileDragOver)
    {
        g.setColour(kBgObsidian.withAlpha(0.78f));
        g.fillRoundedRectangle(bounds.reduced(2.0f), 6.0f);
        g.setColour(kGold);
        g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
        g.drawText("DROP .WAV / .AIFF TO LOAD IR SLOT A   (HOLD SHIFT FOR SLOT B)",
                   bounds.toNearestInt(), juce::Justification::centred);
    }
}

//==============================================================================
// NConvAudioProcessorEditor
//==============================================================================
NConvAudioProcessorEditor::NConvAudioProcessorEditor(NConvAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("solidOn", true);
    powerBtn.getProperties().set("accent", "eab354");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NConv::params::kPower, powerBtn);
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

    mixLockBtn.getProperties().set("accent", "eab354");
    mixLockAtt = std::make_unique<ButtonAttachment>(apvts, NConv::params::kMixLock, mixLockBtn);
    addAndMakeVisible(mixLockBtn);

    killDryBtn.getProperties().set("accent", "e87b4a");
    killDryAtt = std::make_unique<ButtonAttachment>(apvts, NConv::params::kKillDry, killDryBtn);
    addAndMakeVisible(killDryBtn);

    auto stepIr = [this](int delta)
    {
        const bool shiftHeld = juce::ModifierKeys::getCurrentModifiers().isShiftDown();
        const bool customA = processor.getDsp().isCustomIrActive(false);
        const bool customB = processor.getDsp().isCustomIrActive(true);
        const bool targetB = shiftHeld || (!customA && customB);
        if (processor.getDsp().isCustomIrActive(targetB)
            && processor.getDsp().getCustomIrFolderCount(targetB) > 1)
        {
            juce::String err;
            processor.stepCustomIr(delta, err, targetB);
        }
        else
        {
            auto& st = processor.getState();
            const int curBank = nbundle::dsp::loadInt(st, targetB ? NConv::params::kIrBankB : NConv::params::kIrBank, targetB ? 2 : 1);
            const int nextBank = ((curBank + delta) % NConv::params::kIrBankCount + NConv::params::kIrBankCount) % NConv::params::kIrBankCount;
            processor.selectBuiltInIr(nextBank, targetB);
        }
        refreshControlStates();
    };

    prevIrBtn.getProperties().set("accent", "42b8d4");
    prevIrBtn.setTooltip("Previous IR in folder (Shift+click for Slot B)");
    prevIrBtn.onClick = [stepIr] { stepIr(-1); };
    addAndMakeVisible(prevIrBtn);

    loadIrBtn.getProperties().set("accent", "42b8d4");
    loadIrBtn.onClick = [this] { loadCustomIrDialog(false); };
    addAndMakeVisible(loadIrBtn);

    nextIrBtn.getProperties().set("accent", "42b8d4");
    nextIrBtn.setTooltip("Next IR in folder (Shift+click for Slot B)");
    nextIrBtn.onClick = [stepIr] { stepIr(1); };
    addAndMakeVisible(nextIrBtn);

    loadIrBBtn.getProperties().set("accent", "c78cff");
    loadIrBBtn.onClick = [this] { loadCustomIrDialog(true); };
    addAndMakeVisible(loadIrBBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<NConvOledDisplay>(processor);
    oledDisplay->onIrDropped = [this] { refreshControlStates(); };
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: IR Engine
    for (int i = 0; i < NConv::params::kIrBankCount; ++i)
    {
        auto& b = irBankBtns[static_cast<size_t>(i)];
        b.setButtonText(NConv::params::kIrBankShortNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            processor.selectBuiltInIr(i, false);
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    autoNormBtn.getProperties().set("accent", "42c288");
    autoNormBtn.setTooltip("ITU-R BS.1770 K-weighted LUFS Auto-Normalize");
    autoNormAtt = std::make_unique<ButtonAttachment>(apvts, NConv::params::kIrAutoNorm, autoNormBtn);
    addAndMakeVisible(autoNormBtn);

    for (int i = 0; i < NConv::params::kIrBankCount; ++i)
        irBankBBox.addItem(NConv::params::kIrBankNames[static_cast<size_t>(i)], i + 1);
    irBankBBox.onChange = [this]
    {
        const int id = irBankBBox.getSelectedId();
        if (id >= 1 && id <= NConv::params::kIrBankCount)
        {
            processor.selectBuiltInIr(id - 1, true);
            refreshControlStates();
        }
    };
    addAndMakeVisible(irBankBBox);

    preDelaySyncBtn.getProperties().set("accent", "42b8d4");
    preDelaySyncAtt = std::make_unique<ButtonAttachment>(apvts, NConv::params::kPreDelaySync, preDelaySyncBtn);
    addAndMakeVisible(preDelaySyncBtn);

    for (int i = 0; i < NConv::params::kPreDelayDivCount; ++i)
        preDelayDivBox.addItem(NConv::params::kPreDelayDivNames[static_cast<size_t>(i)], i + 1);
    preDelayDivAtt = std::make_unique<ComboBoxAttachment>(apvts, NConv::params::kPreDelayDiv, preDelayDivBox);
    addAndMakeVisible(preDelayDivBox);

    reverseBtn.getProperties().set("accent", "c78cff");
    reverseAtt = std::make_unique<ButtonAttachment>(apvts, NConv::params::kReverse, reverseBtn);
    addAndMakeVisible(reverseBtn);

    auto initKnob = [this](juce::Slider& s, const juce::String& accent, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        addAndMakeVisible(s);
    };

    initKnob(preDelaySlider,  "42b8d4", 12.0);
    initKnob(irStartSlider,   "42c288", 0.0);
    initKnob(irTrimSlider,    "eab354", 100.0);
    initKnob(irAttackSlider,  "42c288", 0.0);
    initKnob(irStretchSlider, "42b8d4", 1.0);
    initKnob(decaySlider,     "eab354", 100.0);
    initKnob(irBlendSlider,   "c78cff", 0.0);

    preDelayAtt  = std::make_unique<SliderAttachment>(apvts, NConv::params::kPreDelay,  preDelaySlider);
    irStartAtt   = std::make_unique<SliderAttachment>(apvts, NConv::params::kIrStart,   irStartSlider);
    irTrimAtt    = std::make_unique<SliderAttachment>(apvts, NConv::params::kIrTrim,    irTrimSlider);
    irAttackAtt  = std::make_unique<SliderAttachment>(apvts, NConv::params::kIrAttack,  irAttackSlider);
    irStretchAtt = std::make_unique<SliderAttachment>(apvts, NConv::params::kIrStretch, irStretchSlider);
    decayAtt     = std::make_unique<SliderAttachment>(apvts, NConv::params::kDecay,     decaySlider);
    irBlendAtt   = std::make_unique<SliderAttachment>(apvts, NConv::params::kIrBlend,   irBlendSlider);

    // 3-Band Decay & ER/Late Split Controls (toggled via ER / 3B pill)
    spaceModeBtn.setClickingTogglesState(true);
    spaceModeBtn.getProperties().set("accent", "42b8d4");
    spaceModeBtn.setTooltip("Toggle 3-Band Frequency-Dependent Decay & Early/Late Split controls");
    spaceModeBtn.onClick = [this] { setSpaceControlsMode(spaceModeBtn.getToggleState()); };
    addAndMakeVisible(spaceModeBtn);

    auto initSpaceKnob = [this](juce::Slider& s, const juce::String& accent, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        addChildComponent(s);
    };
    initSpaceKnob(decayLowSlider,  "e87b4a", 100.0);
    initSpaceKnob(decayHighSlider, "4ea8e8", 100.0);
    initSpaceKnob(erSplitSlider,   "42b8d4",  55.0);
    initSpaceKnob(erGainSlider,    "42c288",   0.0, true);
    initSpaceKnob(lateGainSlider,  "eab354",   0.0, true);

    decayLowAtt  = std::make_unique<SliderAttachment>(apvts, NConv::params::kDecayLow,   decayLowSlider);
    decayHighAtt = std::make_unique<SliderAttachment>(apvts, NConv::params::kDecayHigh,  decayHighSlider);
    erSplitAtt   = std::make_unique<SliderAttachment>(apvts, NConv::params::kErSplitMs,  erSplitSlider);
    erGainAtt    = std::make_unique<SliderAttachment>(apvts, NConv::params::kErGainDb,   erGainSlider);
    lateGainAtt  = std::make_unique<SliderAttachment>(apvts, NConv::params::kLateGainDb, lateGainSlider);

    // Card 2: Tone & Master
    extScBtn.getProperties().set("accent", "e87b4a");
    extScAtt = std::make_unique<ButtonAttachment>(apvts, NConv::params::kExtSc, extScBtn);
    addAndMakeVisible(extScBtn);

    initKnob(hpfSlider,     "42c288", 60.0);
    initKnob(eqLowSlider,   "e87b4a", 0.0, true);
    initKnob(eqMidSlider,   "4ea8e8", 0.0, true);
    initKnob(eqHighSlider,  "c78cff", 0.0, true);
    initKnob(lpfSlider,     "eab354", 14000.0);
    initKnob(widthSlider,   "42b8d4", 100.0);
    initKnob(tailModSlider, "c78cff", 0.0);
    initKnob(duckSlider,    "e87b4a", 0.0);
    initKnob(mixSlider,     "eab354", 38.0);
    initKnob(outputSlider,  "eab354", 0.0, true);

    hpfAtt     = std::make_unique<SliderAttachment>(apvts, NConv::params::kHpf,        hpfSlider);
    eqLowAtt   = std::make_unique<SliderAttachment>(apvts, NConv::params::kEqLowGain,  eqLowSlider);
    eqMidAtt   = std::make_unique<SliderAttachment>(apvts, NConv::params::kEqMidGain,  eqMidSlider);
    eqHighAtt  = std::make_unique<SliderAttachment>(apvts, NConv::params::kEqHighGain, eqHighSlider);
    lpfAtt     = std::make_unique<SliderAttachment>(apvts, NConv::params::kLpf,        lpfSlider);
    widthAtt   = std::make_unique<SliderAttachment>(apvts, NConv::params::kWidth,      widthSlider);
    tailModAtt = std::make_unique<SliderAttachment>(apvts, NConv::params::kTailMod,    tailModSlider);
    duckAtt    = std::make_unique<SliderAttachment>(apvts, NConv::params::kDuck,       duckSlider);
    mixAtt     = std::make_unique<SliderAttachment>(apvts, NConv::params::kMix,        mixSlider);
    outputAtt  = std::make_unique<SliderAttachment>(apvts, NConv::params::kOutput,     outputSlider);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nConv";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& pSpec = NConv::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = pSpec.name;
            e.category = pSpec.category;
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

    const float savedScale = nbundle::loadSavedUiScale("nConv", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseW, kBaseH);
    applyUiScale(scaleIndex, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NConvAudioProcessorEditor::~NConvAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NConvAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nConv")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NConvAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    setSize(kBaseW, kBaseH);
    if (persist)
        nbundle::saveUiScale("nConv", s);
}

void NConvAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nConv Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NConvAudioProcessorEditor> safeThis(this);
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

void NConvAudioProcessorEditor::loadCustomIrDialog(bool slotB)
{
    fileChooser = std::make_unique<juce::FileChooser>(
        slotB ? "Load Impulse Response Slot B (.wav / .aiff)" : "Load Impulse Response Slot A (.wav / .aiff)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.wav;*.aiff;*.aif");
    juce::Component::SafePointer<NConvAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis, slotB](const juce::FileChooser& fc)
        {
            if (safeThis == nullptr)
                return;
            auto file = fc.getResult();
            if (file.existsAsFile())
            {
                juce::String err;
                if (safeThis->processor.loadCustomIr(file, err, slotB))
                    safeThis->refreshControlStates();
            }
        });
}

void NConvAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NConvAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const int irBank  = nbundle::dsp::loadInt(apvts, NConv::params::kIrBank, 1);
    const int irBankB = nbundle::dsp::loadInt(apvts, NConv::params::kIrBankB, 2);
    const bool customA = processor.getDsp().isCustomIrActive(false);
    const bool customB = processor.getDsp().isCustomIrActive(true);
    const bool killDryOn = nbundle::dsp::loadBool(apvts, NConv::params::kKillDry, false);
    const bool syncOn = nbundle::dsp::loadBool(apvts, NConv::params::kPreDelaySync, false);

    for (int i = 0; i < NConv::params::kIrBankCount; ++i)
        irBankBtns[static_cast<size_t>(i)].setToggleState(!customA && i == irBank, juce::dontSendNotification);

    if (irBankBBox.getSelectedId() != irBankB + 1)
        irBankBBox.setSelectedId(irBankB + 1, juce::dontSendNotification);

    loadIrBtn.setToggleState(customA, juce::dontSendNotification);
    loadIrBBtn.setToggleState(customB, juce::dontSendNotification);

    // Dual IR blending always remains available (including with Custom IR A and/or B)
    irBankBBox.setEnabled(true);
    irBlendSlider.setEnabled(true);
    preDelaySlider.setEnabled(!syncOn);
    preDelayDivBox.setEnabled(syncOn);
    mixSlider.setEnabled(!killDryOn);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NConvAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          currentMeters.duckGrDb, true);
    refreshControlStates();

    // Only repaint lower readout cards when displayed values or IR status actually change
    uint64_t hash = 14695981039346656037ULL;
    auto mixVal = [&](double v) {
        const auto bits = static_cast<uint64_t>(std::llround(v * 1000.0));
        hash ^= bits;
        hash *= 1099511628211ULL;
    };
    auto& apvts = processor.getState();
    mixVal(nbundle::dsp::loadInt(apvts, NConv::params::kIrBank, 1));
    mixVal(nbundle::dsp::loadInt(apvts, NConv::params::kIrBankB, 2));
    mixVal(currentMeters.irLengthMs);
    mixVal(currentMeters.customIrActive ? 1.0 : 0.0);
    mixVal(currentMeters.customIrBActive ? 1.0 : 0.0);
    mixVal(currentMeters.trueStereoActive ? 1.0 : 0.0);
    mixVal(static_cast<double>(processor.getDsp().getCustomIrName(false).hashCode64()));
    mixVal(static_cast<double>(processor.getDsp().getCustomIrName(true).hashCode64()));
    mixVal(preDelaySlider.getValue());
    mixVal(preDelaySyncBtn.getToggleState() ? 1.0 : 0.0);
    mixVal(preDelayDivBox.getSelectedItemIndex());
    mixVal(irStartSlider.getValue());
    mixVal(irTrimSlider.getValue());
    mixVal(irAttackSlider.getValue());
    mixVal(irStretchSlider.getValue());
    mixVal(decaySlider.getValue());
    mixVal(irBlendSlider.getValue());
    mixVal(decayLowSlider.getValue());
    mixVal(decayHighSlider.getValue());
    mixVal(erSplitSlider.getValue());
    mixVal(erGainSlider.getValue());
    mixVal(lateGainSlider.getValue());
    mixVal(showSpaceControls ? 1.0 : 0.0);
    mixVal(hpfSlider.getValue());
    mixVal(eqLowSlider.getValue());
    mixVal(eqMidSlider.getValue());
    mixVal(eqHighSlider.getValue());
    mixVal(lpfSlider.getValue());
    mixVal(widthSlider.getValue());
    mixVal(tailModSlider.getValue());
    mixVal(duckSlider.getValue());
    mixVal(extScBtn.getToggleState() ? 1.0 : 0.0);
    mixVal(mixSlider.getValue());
    mixVal(killDryBtn.getToggleState() ? 1.0 : 0.0);
    mixVal(outputSlider.getValue());

    if (hash != lastReadoutHash)
    {
        lastReadoutHash = hash;
        repaint(0, 272, kBaseW, kBaseH - 272);
    }
}

void NConvAudioProcessorEditor::setSpaceControlsMode(bool showSpace)
{
    showSpaceControls = showSpace;
    const bool showBase = !showSpaceControls;
    for (juce::Component* c : std::initializer_list<juce::Component*>{
             &preDelaySlider, &irStartSlider, &irTrimSlider, &irAttackSlider, &irStretchSlider, &decaySlider, &irBlendSlider })
        c->setVisible(showBase);
    for (juce::Component* c : std::initializer_list<juce::Component*>{
             &decayLowSlider, &decayHighSlider, &erSplitSlider, &erGainSlider, &lateGainSlider })
        c->setVisible(showSpaceControls);
    repaint(0, 272, kBaseW, kBaseH - 272);
}

void NConvAudioProcessorEditor::resized()
{
    // Top bar (y=0..48)
    powerBtn.setBounds(142, 11, 26, 26);
    prevPresetBtn.setBounds(174, 11, 22, 26);
    presetDisplay.setBounds(198, 10, 206, 28);
    nextPresetBtn.setBounds(406, 11, 22, 26);
    savePresetBtn.setBounds(432, 11, 42, 26);

    slotABtn.setBounds(480, 11, 22, 26);
    copyABBtn.setBounds(504, 11, 18, 26);
    slotBBtn.setBounds(524, 11, 22, 26);
    undoBtn.setBounds(552, 11, 40, 26);
    redoBtn.setBounds(594, 11, 40, 26);

    mixLockBtn.setBounds(640, 11, 46, 26);
    killDryBtn.setBounds(690, 11, 64, 26);
    prevIrBtn.setBounds(760, 11, 22, 26);
    loadIrBtn.setBounds(784, 11, 56, 26);
    nextIrBtn.setBounds(842, 11, 22, 26);
    loadIrBBtn.setBounds(870, 11, 58, 26);
    scaleBtn.setBounds(936, 11, 50, 26);

    // Upper Deck (y=58..264)
    if (oledDisplay)
        oledDisplay->setBounds(12, 58, 890, 206);
    meterBridge.setBounds(910, 58, 78, 206);

    // Card 1: IR Engine (x=12..532, y=274..548)
    autoNormBtn.setBounds(108, 280, 72, 22);
    irBankBBox.setBounds(212, 280, 120, 22);
    preDelaySyncBtn.setBounds(336, 280, 46, 22);
    preDelayDivBox.setBounds(386, 280, 74, 22);
    reverseBtn.setBounds(464, 280, 56, 22);

    for (int i = 0; i < NConv::params::kIrBankCount; ++i)
    {
        const int col = i % 4;
        const int row = i / 4;
        irBankBtns[static_cast<size_t>(i)].setBounds(24 + col * 124, 310 + row * 29, 118, 24);
    }

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    // 7 knobs evenly spaced across Card 1 (x=24..520)
    placeKnob(preDelaySlider,   59, 404, 44);
    placeKnob(irStartSlider,   130, 404, 44);
    placeKnob(irTrimSlider,    201, 404, 44);
    placeKnob(irAttackSlider,  272, 404, 44);
    placeKnob(irStretchSlider, 343, 404, 44);
    placeKnob(decaySlider,     414, 404, 44);
    placeKnob(irBlendSlider,   485, 404, 44);

    // 5 Space Shaping knobs (3-Band Decay & ER/Late) when ER/3B active
    placeKnob(decayLowSlider,   76, 400, 50);
    placeKnob(decayHighSlider, 174, 400, 50);
    placeKnob(erSplitSlider,   272, 400, 50);
    placeKnob(erGainSlider,    370, 400, 50);
    placeKnob(lateGainSlider,  468, 400, 50);

    // Card 2: Tone & Master (x=542..988, y=274..548) — 2x5 symmetric grid
    spaceModeBtn.setBounds(838, 280, 68, 22);
    extScBtn.setBounds(912, 280, 64, 22);

    placeKnob(hpfSlider,     596, 326, 44);
    placeKnob(eqLowSlider,   680, 326, 44);
    placeKnob(eqMidSlider,   765, 326, 44);
    placeKnob(eqHighSlider,  850, 326, 44);
    placeKnob(lpfSlider,     934, 326, 44);

    placeKnob(widthSlider,   596, 438, 44);
    placeKnob(tailModSlider, 680, 438, 44);
    placeKnob(duckSlider,    765, 438, 44);
    placeKnob(mixSlider,     850, 438, 44);
    placeKnob(outputSlider,  934, 438, 44);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NConvAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 14, 4, 124, 40 }, "nConv", "CONVOLUTION ENGINE");

    // Lower Cards
    nbundle::drawCard(g, { 12, 274, 520, 274 },  "IR ENGINE",     kGold);
    nbundle::drawCard(g, { 542, 274, 446, 274 }, "TONE & MASTER", kSky);

    auto& apvts = processor.getState();
    const int   irBank       = nbundle::dsp::loadInt  (apvts, NConv::params::kIrBank, 1);
    const int   irBankB      = nbundle::dsp::loadInt  (apvts, NConv::params::kIrBankB, 2);
    const float irBlend      = nbundle::dsp::loadFloat(apvts, NConv::params::kIrBlend, 0.0f);
    const float preDelayMs   = nbundle::dsp::loadFloat(apvts, NConv::params::kPreDelay, 12.0f);
    const bool  preDelaySync = nbundle::dsp::loadBool (apvts, NConv::params::kPreDelaySync, false);
    const int   preDelayDiv  = std::clamp(nbundle::dsp::loadInt(apvts, NConv::params::kPreDelayDiv, 3),
                                          0, NConv::params::kPreDelayDivCount - 1);
    const float irStart      = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStart, 0.0f);
    const float irTrim       = nbundle::dsp::loadFloat(apvts, NConv::params::kIrTrim, 100.0f);
    const float irAttack     = nbundle::dsp::loadFloat(apvts, NConv::params::kIrAttack, 0.0f);
    const float irStretch    = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStretch, 1.0f);
    const float decay        = nbundle::dsp::loadFloat(apvts, NConv::params::kDecay, 100.0f);
    const float hpfHz        = nbundle::dsp::loadFloat(apvts, NConv::params::kHpf, 60.0f);
    const float eqLowDb      = nbundle::dsp::loadFloat(apvts, NConv::params::kEqLowGain, 0.0f);
    const float eqMidDb      = nbundle::dsp::loadFloat(apvts, NConv::params::kEqMidGain, 0.0f);
    const float eqHighDb     = nbundle::dsp::loadFloat(apvts, NConv::params::kEqHighGain, 0.0f);
    const float lpfHz        = nbundle::dsp::loadFloat(apvts, NConv::params::kLpf, 14000.0f);
    const float widthPct     = nbundle::dsp::loadFloat(apvts, NConv::params::kWidth, 100.0f);
    const float tailModPct   = nbundle::dsp::loadFloat(apvts, NConv::params::kTailMod, 0.0f);
    const float duckPct      = nbundle::dsp::loadFloat(apvts, NConv::params::kDuck, 0.0f);
    const bool  extSc        = nbundle::dsp::loadBool (apvts, NConv::params::kExtSc, false);
    const float mixPct       = nbundle::dsp::loadFloat(apvts, NConv::params::kMix, 38.0f);
    const bool  killDry      = nbundle::dsp::loadBool (apvts, NConv::params::kKillDry, false);
    const float outDb        = nbundle::dsp::loadFloat(apvts, NConv::params::kOutput, 0.0f);

    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("IR B", 182, 280, 26, 22, juce::Justification::centredRight);

    // Card 1 Knobs (Standard IR Shaping OR 3-Band Decay / ER-Late view)
    if (showSpaceControls)
    {
        const float dLo    = nbundle::dsp::loadFloat(apvts, NConv::params::kDecayLow,   100.0f);
        const float dHi    = nbundle::dsp::loadFloat(apvts, NConv::params::kDecayHigh,  100.0f);
        const float erMs   = nbundle::dsp::loadFloat(apvts, NConv::params::kErSplitMs,   55.0f);
        const float erDb   = nbundle::dsp::loadFloat(apvts, NConv::params::kErGainDb,     0.0f);
        const float lateDb = nbundle::dsp::loadFloat(apvts, NConv::params::kLateGainDb,   0.0f);
        nbundle::drawKnobReadout(g, decayLowSlider,  "DECAY LO", nbundle::fmtPct(dLo));
        nbundle::drawKnobReadout(g, decayHighSlider, "DECAY HI", nbundle::fmtPct(dHi));
        nbundle::drawKnobReadout(g, erSplitSlider,   "ER SPLIT", nbundle::fmtMs(erMs));
        nbundle::drawKnobReadout(g, erGainSlider,    "ER GAIN",  nbundle::fmtDb(erDb));
        nbundle::drawKnobReadout(g, lateGainSlider,  "LATE",     nbundle::fmtDb(lateDb));
    }
    else
    {
        const juce::String preVal = preDelaySync
            ? juce::String(NConv::params::kPreDelayDivNames[static_cast<size_t>(preDelayDiv)])
            : nbundle::fmtMs(preDelayMs);
        nbundle::drawKnobReadout(g, preDelaySlider,  "PRE-DEL", preVal);
        nbundle::drawKnobReadout(g, irStartSlider,   "START",   nbundle::fmtPct(irStart));
        nbundle::drawKnobReadout(g, irTrimSlider,    "LENGTH",  nbundle::fmtPct(irTrim));
        nbundle::drawKnobReadout(g, irAttackSlider,  "ATTACK",  nbundle::fmtMs(irAttack));
        nbundle::drawKnobReadout(g, irStretchSlider, "STRETCH", juce::String(irStretch, 2) + "x");
        nbundle::drawKnobReadout(g, decaySlider,     "DECAY",   nbundle::fmtPct(decay));
        nbundle::drawKnobReadout(g, irBlendSlider,   "BLEND",   nbundle::fmtPct(irBlend));
    }

    // Card 1 Bottom Status Pill
    const juce::Rectangle<float> statusPill(24.0f, 502.0f, 496.0f, 30.0f);
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(statusPill, 5.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(statusPill, 5.0f, 1.0f);

    const auto slotAName = currentMeters.customIrActive
        ? ("CUSTOM: " + processor.getDsp().getCustomIrName(false))
        : juce::String(NConv::params::kIrBankNames[static_cast<size_t>(std::clamp(irBank, 0, NConv::params::kIrBankCount - 1))]);
    const auto slotBName = currentMeters.customIrBActive
        ? ("CUSTOM: " + processor.getDsp().getCustomIrName(true))
        : juce::String(NConv::params::kIrBankNames[static_cast<size_t>(std::clamp(irBankB, 0, NConv::params::kIrBankCount - 1))]);

    const juce::String dot = juce::String::fromUTF8("  \xe2\x80\xa2  ");
    const juce::String modeSuffix = currentMeters.trueStereoActive
        ? (dot + "TRUE STEREO 4CH")
        : (dot + "ZERO-LATENCY FFT");
    const juce::String irDesc = (irBlend > 0.5f)
        ? ("BLEND: " + slotAName + " / " + slotBName + " (" + nbundle::fmtPct(irBlend) + ")" + dot + nbundle::fmtMs(currentMeters.irLengthMs))
        : (slotAName + dot + nbundle::fmtMs(currentMeters.irLengthMs) + modeSuffix);

    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.setColour((currentMeters.customIrActive || currentMeters.customIrBActive) ? kCyan : kTextMuted);
    g.drawFittedText(irDesc, statusPill.toNearestInt().reduced(10, 2), juce::Justification::centred, 1);

    // Card 2 Knobs
    nbundle::drawKnobReadout(g, hpfSlider,     "HPF",      nbundle::fmtFreq(hpfHz));
    nbundle::drawKnobReadout(g, eqLowSlider,   "LOW",      nbundle::fmtDb(eqLowDb));
    nbundle::drawKnobReadout(g, eqMidSlider,   "MID",      nbundle::fmtDb(eqMidDb));
    nbundle::drawKnobReadout(g, eqHighSlider,  "HIGH",     nbundle::fmtDb(eqHighDb));
    nbundle::drawKnobReadout(g, lpfSlider,     "LPF",      nbundle::fmtFreq(lpfHz));
    nbundle::drawKnobReadout(g, widthSlider,   "WIDTH",    nbundle::fmtPct(widthPct));
    nbundle::drawKnobReadout(g, tailModSlider, "TAIL MOD", nbundle::fmtPct(tailModPct));
    nbundle::drawKnobReadout(g, duckSlider,    extSc ? "DUCK (SC)" : "DUCK", nbundle::fmtPct(duckPct));
    nbundle::drawKnobReadout(g, mixSlider,     "MIX",      killDry ? "KILL DRY" : nbundle::fmtPct(mixPct));
    nbundle::drawKnobReadout(g, outputSlider,  "OUTPUT",   nbundle::fmtDb(outDb));
}

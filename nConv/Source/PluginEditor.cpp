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

void NConvOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const auto eqBox = getEqBox();
    const auto pos = e.position;
    if (!eqBox.expanded(12.0f).contains(pos))
    {
        if (hoverEqHandle != 0)
        {
            hoverEqHandle = 0;
            setMouseCursor(juce::MouseCursor::NormalCursor);
            repaint();
        }
        return;
    }

    auto& apvts = processor.getState();
    const float hpf = nbundle::dsp::loadFloat(apvts, NConv::params::kHpf, 60.0f);
    const float lpf = nbundle::dsp::loadFloat(apvts, NConv::params::kLpf, 14000.0f);

    auto ptFor = [&](float freq) -> juce::Point<float>
    {
        const double mag = processor.getDsp().getColorEqMagnitude(freq, hpf, lpf);
        const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
        return { freqToX(freq, eqBox), dbToY(db, eqBox, -18.0f, 6.0f) };
    };

    const float dHpf = pos.getDistanceFrom(ptFor(hpf));
    const float dLpf = pos.getDistanceFrom(ptFor(lpf));
    int newHover = 0;
    if (dHpf < 14.0f || dLpf < 14.0f)
        newHover = (dHpf <= dLpf) ? 1 : 2;

    if (newHover != hoverEqHandle)
    {
        hoverEqHandle = newHover;
        setMouseCursor(hoverEqHandle != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void NConvOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (hoverEqHandle != 0 && activeEqHandle == 0)
    {
        hoverEqHandle = 0;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void NConvOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto eqBox = getEqBox();
    if (!eqBox.expanded(12.0f).contains(e.position))
        return;

    auto& apvts = processor.getState();
    const float hpf = nbundle::dsp::loadFloat(apvts, NConv::params::kHpf, 60.0f);
    const float lpf = nbundle::dsp::loadFloat(apvts, NConv::params::kLpf, 14000.0f);

    auto ptFor = [&](float freq) -> juce::Point<float>
    {
        const double mag = processor.getDsp().getColorEqMagnitude(freq, hpf, lpf);
        const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
        return { freqToX(freq, eqBox), dbToY(db, eqBox, -18.0f, 6.0f) };
    };

    const float dHpf = e.position.getDistanceFrom(ptFor(hpf));
    const float dLpf = e.position.getDistanceFrom(ptFor(lpf));
    activeEqHandle = (dHpf <= dLpf) ? 1 : 2;
    mouseDrag(e);
}

void NConvOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (activeEqHandle == 0)
        return;
    const auto eqBox = getEqBox();
    const float freq = xToFreq(e.position.x, eqBox);
    auto& apvts = processor.getState();
    if (activeEqHandle == 1)
        nbundle::dsp::setParamPlain(apvts, NConv::params::kHpf, std::clamp(freq, 20.0f, 800.0f));
    else
        nbundle::dsp::setParamPlain(apvts, NConv::params::kLpf, std::clamp(freq, 1000.0f, 20000.0f));
    repaint();
}

void NConvOledDisplay::mouseUp(const juce::MouseEvent&)
{
    activeEqHandle = 0;
}

void NConvOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED panel
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(bounds, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);

    auto& apvts = processor.getState();
    const int   irBank     = nbundle::dsp::loadInt  (apvts, NConv::params::kIrBank, 1);
    const int   irBankB    = nbundle::dsp::loadInt  (apvts, NConv::params::kIrBankB, 2);
    const float irBlend    = nbundle::dsp::loadFloat(apvts, NConv::params::kIrBlend, 0.0f);
    const float preDelayMs = nbundle::dsp::loadFloat(apvts, NConv::params::kPreDelay, 12.0f);
    const float irTrim     = nbundle::dsp::loadFloat(apvts, NConv::params::kIrTrim, 100.0f);
    const float irStretch  = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStretch, 1.0f);
    const float decay      = nbundle::dsp::loadFloat(apvts, NConv::params::kDecay, 100.0f);
    const bool  reverseIr  = nbundle::dsp::loadBool (apvts, NConv::params::kReverse, false);
    const float hpfHz      = nbundle::dsp::loadFloat(apvts, NConv::params::kHpf, 60.0f);
    const float lpfHz      = nbundle::dsp::loadFloat(apvts, NConv::params::kLpf, 14000.0f);
    const float widthPct   = nbundle::dsp::loadFloat(apvts, NConv::params::kWidth, 100.0f);
    const bool  killDry    = nbundle::dsp::loadBool (apvts, NConv::params::kKillDry, false);

    // Top OLED status strip (y = 8..30)
    const auto nameA = juce::String(NConv::params::kIrBankShortNames[static_cast<size_t>(std::clamp(irBank, 0, NConv::params::kIrBankCount - 1))]);
    const auto nameB = juce::String(NConv::params::kIrBankShortNames[static_cast<size_t>(std::clamp(irBankB, 0, NConv::params::kIrBankCount - 1))]);
    const juce::String irTitle = latestMeters.customIrActive
        ? ("CUSTOM IR: " + processor.getDsp().getCustomIrName().toUpperCase())
        : (irBlend > 0.5f
            ? ("IR A+B: " + nameA + " + " + nameB + " (" + nbundle::fmtPct(irBlend) + ")")
            : ("IR BANK: " + nameA));

    g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    g.setColour(latestMeters.customIrActive ? kCyan : kGold);
    g.drawFittedText(irTitle, 14, 9, 340, 18, juce::Justification::centredLeft, 1);

    const juce::String metaText = "LEN: " + nbundle::fmtMs(latestMeters.irLengthMs)
                                + (std::abs(irStretch - 1.0f) > 0.01f ? ("  •  " + juce::String(irStretch, 2) + "x") : "")
                                + (reverseIr ? "  •  REV" : "")
                                + (killDry ? "  •  KILL DRY" : "");
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText(metaText, 360, 9, 240, 18, juce::Justification::centred);

    const juce::String rightMeta = "PRE: " + nbundle::fmtMs(preDelayMs)
                                 + "  •  TRIM: " + nbundle::fmtPct(irTrim)
                                 + "  •  WIDTH: " + nbundle::fmtPct(widthPct);
    g.drawText(rightMeta, static_cast<int>(bounds.getWidth()) - 285, 9, 272, 18, juce::Justification::centredRight);

    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawHorizontalLine(32, 12.0f, bounds.getWidth() - 12.0f);

    const auto plotArea = juce::Rectangle<float>(12.0f, 38.0f, bounds.getWidth() - 24.0f, bounds.getHeight() - 48.0f);
    const float waveW = plotArea.getWidth() * 0.62f;
    const auto waveZone = juce::Rectangle<float>(plotArea.getX(), plotArea.getY(), waveW, plotArea.getHeight());
    const auto eqZone   = juce::Rectangle<float>(waveZone.getRight() + 14.0f, plotArea.getY(),
                                                 plotArea.getWidth() - waveW - 14.0f, plotArea.getHeight());

    //--------------------------------------------------------------------------
    // ZONE 1: Impulse Response Waveform & Pre-Delay / Decay Envelope
    //--------------------------------------------------------------------------
    {
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("IMPULSE RESPONSE ENVELOPE", waveZone.getX(), waveZone.getY(), 200.0f, 14.0f, juce::Justification::centredLeft);

        g.setColour(kGold.withAlpha(0.85f));
        g.drawText("DECAY " + nbundle::fmtPct(decay), waveZone.getRight() - 100.0f, waveZone.getY(), 100.0f, 14.0f, juce::Justification::centredRight);

        const auto wfBox = waveZone.withTrimmedTop(18.0f).withTrimmedBottom(14.0f);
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
        const float totalSpanMs = std::max(50.0f, latestMeters.irLengthMs + preDelayMs);
        const float pdFrac = std::clamp(preDelayMs / totalSpanMs, 0.0f, 0.35f);
        const float pdW = wfBox.getWidth() * pdFrac;
        if (pdW > 2.0f)
        {
            g.setColour(kCyan.withAlpha(0.14f));
            g.fillRect(wfBox.getX() + 1.0f, wfBox.getY() + 1.0f, pdW, wfBox.getHeight() - 2.0f);
            g.setColour(kCyan.withAlpha(0.65f));
            g.drawVerticalLine(juce::roundToInt(wfBox.getX() + pdW), wfBox.getY() + 2.0f, wfBox.getBottom() - 2.0f);
        }

        // Mirrored IR envelope polygon
        const auto irPlot = wfBox.withTrimmedLeft(pdW + 2.0f).reduced(2.0f, 4.0f);
        const int numPts = static_cast<int>(irWaveform.size());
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
        }

        // Bottom time scale labels
        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(kTextDim);
        g.drawText("0 ms", wfBox.getX(), wfBox.getBottom() + 2.0f, 50.0f, 11.0f, juce::Justification::centredLeft);
        g.drawText(nbundle::fmtMs(totalSpanMs * 0.5), wfBox.getCentreX() - 35.0f, wfBox.getBottom() + 2.0f, 70.0f, 11.0f, juce::Justification::centred);
        g.drawText(nbundle::fmtMs(totalSpanMs), wfBox.getRight() - 60.0f, wfBox.getBottom() + 2.0f, 60.0f, 11.0f, juce::Justification::centredRight);
    }

    //--------------------------------------------------------------------------
    // ZONE 2: Interactive Tail EQ Curve (HPF / LPF)
    //--------------------------------------------------------------------------
    {
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("TAIL EQ RESPONSE", eqZone.getX(), eqZone.getY(), 140.0f, 14.0f, juce::Justification::centredLeft);

        g.setColour(kEmerald.withAlpha(0.90f));
        g.drawText(nbundle::fmtFreq(hpfHz) + " - " + nbundle::fmtFreq(lpfHz),
                   eqZone.getRight() - 140.0f, eqZone.getY(), 140.0f, 14.0f, juce::Justification::centredRight);

        const auto eqBox = getEqBox();
        g.setColour(kCardBg.withAlpha(0.45f));
        g.fillRoundedRectangle(eqBox, 4.0f);
        g.setColour(kCardBorder.withAlpha(0.65f));
        g.drawRoundedRectangle(eqBox, 4.0f, 1.0f);

        // 0 dB reference line & log freq grid
        const float y0 = dbToY(0.0f, eqBox, -18.0f, 6.0f);
        g.setColour(kCardBorder.withAlpha(0.5f));
        g.drawHorizontalLine(juce::roundToInt(y0), eqBox.getX() + 2.0f, eqBox.getRight() - 2.0f);
        for (float gf : { 100.0f, 1000.0f, 10000.0f })
        {
            const float gx = freqToX(gf, eqBox);
            g.drawVerticalLine(juce::roundToInt(gx), eqBox.getY() + 2.0f, eqBox.getBottom() - 2.0f);
        }

        juce::Path eqPath;
        juce::Path eqFill;
        constexpr int nPts = 96;
        for (int i = 0; i < nPts; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(nPts - 1);
            const float freq = 20.0f * std::pow(1000.0f, norm);
            const double mag = processor.getDsp().getColorEqMagnitude(freq, hpfHz, lpfHz);
            const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
            const float px = eqBox.getX() + norm * eqBox.getWidth();
            const float py = dbToY(db, eqBox, -18.0f, 6.0f);
            if (i == 0)
            {
                eqPath.startNewSubPath(px, py);
                eqFill.startNewSubPath(px, eqBox.getBottom());
                eqFill.lineTo(px, py);
            }
            else
            {
                eqPath.lineTo(px, py);
                eqFill.lineTo(px, py);
            }
        }
        eqFill.lineTo(eqBox.getRight(), eqBox.getBottom());
        eqFill.closeSubPath();

        g.setColour(kSky.withAlpha(0.14f));
        g.fillPath(eqFill);
        g.setColour(kSky);
        g.strokePath(eqPath, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        auto drawNode = [&](float freq, juce::Colour col, bool active)
        {
            const double mag = processor.getDsp().getColorEqMagnitude(freq, hpfHz, lpfHz);
            const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
            const float cx = freqToX(freq, eqBox);
            const float cy = dbToY(db, eqBox, -18.0f, 6.0f);
            const float r = active ? 5.5f : 4.2f;
            g.setColour(col.withAlpha(0.28f));
            g.fillEllipse(cx - r * 1.6f, cy - r * 1.6f, r * 3.2f, r * 3.2f);
            g.setColour(col);
            g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
        };

        drawNode(hpfHz, kEmerald, hoverEqHandle == 1 || activeEqHandle == 1);
        drawNode(lpfHz, kGold,    hoverEqHandle == 2 || activeEqHandle == 2);

        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(kTextDim);
        g.drawText("20 Hz", eqBox.getX(), eqBox.getBottom() + 2.0f, 45.0f, 11.0f, juce::Justification::centredLeft);
        g.drawText("1 kHz", freqToX(1000.0f, eqBox) - 22.0f, eqBox.getBottom() + 2.0f, 44.0f, 11.0f, juce::Justification::centred);
        g.drawText("20 kHz", eqBox.getRight() - 48.0f, eqBox.getBottom() + 2.0f, 48.0f, 11.0f, juce::Justification::centredRight);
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

    killDryBtn.getProperties().set("accent", "e87b4a");
    killDryAtt = std::make_unique<ButtonAttachment>(apvts, NConv::params::kKillDry, killDryBtn);
    addAndMakeVisible(killDryBtn);

    loadIrBtn.getProperties().set("accent", "42b8d4");
    loadIrBtn.onClick = [this] { loadCustomIrDialog(); };
    addAndMakeVisible(loadIrBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<NConvOledDisplay>(processor);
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
            processor.selectBuiltInIr(i);
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    reverseBtn.getProperties().set("accent", "c78cff");
    reverseAtt = std::make_unique<ButtonAttachment>(apvts, NConv::params::kReverse, reverseBtn);
    addAndMakeVisible(reverseBtn);

    for (int i = 0; i < NConv::params::kIrBankCount; ++i)
        irBankBBox.addItem(NConv::params::kIrBankNames[static_cast<size_t>(i)], i + 1);
    irBankBAtt = std::make_unique<ComboBoxAttachment>(apvts, NConv::params::kIrBankB, irBankBBox);
    addAndMakeVisible(irBankBBox);

    auto initKnob = [this](juce::Slider& s, const juce::String& accent, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        addAndMakeVisible(s);
    };

    initKnob(preDelaySlider,  "42b8d4", 12.0);
    initKnob(irTrimSlider,    "eab354", 100.0);
    initKnob(irStretchSlider, "42b8d4", 1.0);
    initKnob(decaySlider,     "eab354", 100.0);
    initKnob(irBlendSlider,   "c78cff", 0.0);

    preDelayAtt  = std::make_unique<SliderAttachment>(apvts, NConv::params::kPreDelay,  preDelaySlider);
    irTrimAtt    = std::make_unique<SliderAttachment>(apvts, NConv::params::kIrTrim,    irTrimSlider);
    irStretchAtt = std::make_unique<SliderAttachment>(apvts, NConv::params::kIrStretch, irStretchSlider);
    decayAtt     = std::make_unique<SliderAttachment>(apvts, NConv::params::kDecay,     decaySlider);
    irBlendAtt   = std::make_unique<SliderAttachment>(apvts, NConv::params::kIrBlend,   irBlendSlider);

    // Card 2: Tone & Master
    initKnob(hpfSlider,     "42c288", 60.0);
    initKnob(lpfSlider,     "4ea8e8", 14000.0);
    initKnob(widthSlider,   "42b8d4", 100.0);
    initKnob(tailModSlider, "c78cff", 0.0);
    initKnob(duckSlider,    "e87b4a", 0.0);
    initKnob(mixSlider,     "eab354", 38.0);
    initKnob(outputSlider,  "eab354", 0.0, true);

    hpfAtt     = std::make_unique<SliderAttachment>(apvts, NConv::params::kHpf,     hpfSlider);
    lpfAtt     = std::make_unique<SliderAttachment>(apvts, NConv::params::kLpf,     lpfSlider);
    widthAtt   = std::make_unique<SliderAttachment>(apvts, NConv::params::kWidth,   widthSlider);
    tailModAtt = std::make_unique<SliderAttachment>(apvts, NConv::params::kTailMod, tailModSlider);
    duckAtt    = std::make_unique<SliderAttachment>(apvts, NConv::params::kDuck,    duckSlider);
    mixAtt     = std::make_unique<SliderAttachment>(apvts, NConv::params::kMix,     mixSlider);
    outputAtt  = std::make_unique<SliderAttachment>(apvts, NConv::params::kOutput,  outputSlider);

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

    setSize(kBaseW, kBaseH);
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

void NConvAudioProcessorEditor::applyUiScale(int newScaleIndex)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setTransform(juce::AffineTransform::scale(s));
    setSize(juce::roundToInt(kBaseW * s), juce::roundToInt(kBaseH * s));
}

void NConvAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nConv Preset", getUserPresetDir(), "*.xml");
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (file != juce::File())
            {
                if (!file.hasFileExtension(".xml"))
                    file = file.withFileExtension(".xml");
                if (processor.savePresetToFile(file))
                {
                    currentUserPresetPath = file.getFullPathName();
                    updatePresetDisplay();
                    if (presetBrowser) presetBrowser->refresh();
                }
            }
        });
}

void NConvAudioProcessorEditor::loadCustomIrDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Load Impulse Response (.wav / .aiff)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.wav;*.aiff;*.aif");
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (file.existsAsFile())
            {
                juce::String err;
                if (processor.loadCustomIr(file, err))
                    refreshControlStates();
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
    const int irBank = nbundle::dsp::loadInt(apvts, NConv::params::kIrBank, 1);
    const bool customActive = processor.getDsp().isCustomIrActive();
    const bool killDryOn = nbundle::dsp::loadBool(apvts, NConv::params::kKillDry, false);

    for (int i = 0; i < NConv::params::kIrBankCount; ++i)
        irBankBtns[static_cast<size_t>(i)].setToggleState(!customActive && i == irBank, juce::dontSendNotification);

    loadIrBtn.setToggleState(customActive, juce::dontSendNotification);
    irBankBBox.setEnabled(!customActive);
    irBlendSlider.setEnabled(!customActive);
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
    repaint();
}

void NConvAudioProcessorEditor::resized()
{
    // Top bar (y=0..48)
    powerBtn.setBounds(144, 11, 28, 26);
    prevPresetBtn.setBounds(180, 11, 26, 26);
    presetDisplay.setBounds(208, 10, 250, 28);
    nextPresetBtn.setBounds(460, 11, 26, 26);
    savePresetBtn.setBounds(492, 11, 48, 26);

    slotABtn.setBounds(552, 11, 26, 26);
    copyABBtn.setBounds(580, 11, 22, 26);
    slotBBtn.setBounds(604, 11, 26, 26);
    undoBtn.setBounds(642, 11, 46, 26);
    redoBtn.setBounds(690, 11, 46, 26);

    killDryBtn.setBounds(748, 11, 74, 26);
    loadIrBtn.setBounds(830, 11, 80, 26);
    scaleBtn.setBounds(934, 11, 52, 26);

    // Upper Deck (y=58..264)
    if (oledDisplay)
        oledDisplay->setBounds(12, 58, 890, 206);
    meterBridge.setBounds(910, 58, 78, 206);

    // Card 1: IR Engine (x=12..532, y=274..548)
    irBankBBox.setBounds(256, 280, 158, 22);
    reverseBtn.setBounds(424, 280, 96, 22);

    for (int i = 0; i < NConv::params::kIrBankCount; ++i)
    {
        const int col = i % 4;
        const int row = i / 4;
        irBankBtns[static_cast<size_t>(i)].setBounds(24 + col * 124, 312 + row * 32, 118, 26);
    }

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    placeKnob(preDelaySlider,   74, 408, 48);
    placeKnob(irTrimSlider,    173, 408, 48);
    placeKnob(irStretchSlider, 272, 408, 48);
    placeKnob(decaySlider,     371, 408, 48);
    placeKnob(irBlendSlider,   470, 408, 48);

    // Card 2: Tone & Master (x=542..988, y=274..548)
    placeKnob(hpfSlider,     607, 324, 46);
    placeKnob(lpfSlider,     712, 324, 46);
    placeKnob(widthSlider,   818, 324, 46);
    placeKnob(tailModSlider, 923, 324, 46);
    placeKnob(duckSlider,    645, 438, 46);
    placeKnob(mixSlider,     765, 438, 46);
    placeKnob(outputSlider,  885, 438, 46);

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
    const int   irBank     = nbundle::dsp::loadInt  (apvts, NConv::params::kIrBank, 1);
    const int   irBankB    = nbundle::dsp::loadInt  (apvts, NConv::params::kIrBankB, 2);
    const float irBlend    = nbundle::dsp::loadFloat(apvts, NConv::params::kIrBlend, 0.0f);
    const float preDelayMs = nbundle::dsp::loadFloat(apvts, NConv::params::kPreDelay, 12.0f);
    const float irTrim     = nbundle::dsp::loadFloat(apvts, NConv::params::kIrTrim, 100.0f);
    const float irStretch  = nbundle::dsp::loadFloat(apvts, NConv::params::kIrStretch, 1.0f);
    const float decay      = nbundle::dsp::loadFloat(apvts, NConv::params::kDecay, 100.0f);
    const float hpfHz      = nbundle::dsp::loadFloat(apvts, NConv::params::kHpf, 60.0f);
    const float lpfHz      = nbundle::dsp::loadFloat(apvts, NConv::params::kLpf, 14000.0f);
    const float widthPct   = nbundle::dsp::loadFloat(apvts, NConv::params::kWidth, 100.0f);
    const float tailModPct = nbundle::dsp::loadFloat(apvts, NConv::params::kTailMod, 0.0f);
    const float duckPct    = nbundle::dsp::loadFloat(apvts, NConv::params::kDuck, 0.0f);
    const float mixPct     = nbundle::dsp::loadFloat(apvts, NConv::params::kMix, 38.0f);
    const bool  killDry    = nbundle::dsp::loadBool (apvts, NConv::params::kKillDry, false);
    const float outDb      = nbundle::dsp::loadFloat(apvts, NConv::params::kOutput, 0.0f);

    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("IR B", 216, 280, 34, 22, juce::Justification::centredRight);

    // Card 1 Knobs
    nbundle::drawKnobReadout(g, preDelaySlider,  "PRE-DELAY", nbundle::fmtMs(preDelayMs));
    nbundle::drawKnobReadout(g, irTrimSlider,    "IR LENGTH", nbundle::fmtPct(irTrim));
    nbundle::drawKnobReadout(g, irStretchSlider, "STRETCH",   juce::String(irStretch, 2) + "x");
    nbundle::drawKnobReadout(g, decaySlider,     "DECAY",     nbundle::fmtPct(decay));
    nbundle::drawKnobReadout(g, irBlendSlider,   "IR BLEND",  nbundle::fmtPct(irBlend));

    // Card 1 Bottom Status Pill
    const juce::Rectangle<float> statusPill(24.0f, 502.0f, 496.0f, 30.0f);
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(statusPill, 5.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(statusPill, 5.0f, 1.0f);

    const auto bankAName = juce::String(NConv::params::kIrBankNames[static_cast<size_t>(std::clamp(irBank, 0, NConv::params::kIrBankCount - 1))]);
    const auto bankBName = juce::String(NConv::params::kIrBankNames[static_cast<size_t>(std::clamp(irBankB, 0, NConv::params::kIrBankCount - 1))]);
    const juce::String irDesc = currentMeters.customIrActive
        ? ("CUSTOM WAV/AIFF: " + processor.getDsp().getCustomIrName() + "  •  " + nbundle::fmtMs(currentMeters.irLengthMs))
        : (irBlend > 0.5f
            ? ("BLEND: " + bankAName + " / " + bankBName + " (" + nbundle::fmtPct(irBlend) + ")  •  " + nbundle::fmtMs(currentMeters.irLengthMs))
            : ("BANK: " + bankAName + "  •  " + nbundle::fmtMs(currentMeters.irLengthMs) + "  •  ZERO-LATENCY FFT"));
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.setColour(currentMeters.customIrActive ? kCyan : kTextMuted);
    g.drawFittedText(irDesc, statusPill.toNearestInt().reduced(10, 2), juce::Justification::centred, 1);

    // Card 2 Knobs
    nbundle::drawKnobReadout(g, hpfSlider,     "HPF",      nbundle::fmtFreq(hpfHz));
    nbundle::drawKnobReadout(g, lpfSlider,     "LPF",      nbundle::fmtFreq(lpfHz));
    nbundle::drawKnobReadout(g, widthSlider,   "WIDTH",    nbundle::fmtPct(widthPct));
    nbundle::drawKnobReadout(g, tailModSlider, "TAIL MOD", nbundle::fmtPct(tailModPct));
    nbundle::drawKnobReadout(g, duckSlider,    "DUCK",     nbundle::fmtPct(duckPct));
    nbundle::drawKnobReadout(g, mixSlider,     "MIX",      killDry ? "KILL DRY" : nbundle::fmtPct(mixPct));
    nbundle::drawKnobReadout(g, outputSlider,  "OUTPUT",   nbundle::fmtDb(outDb));
}

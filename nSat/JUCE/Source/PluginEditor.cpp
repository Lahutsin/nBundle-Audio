#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1100;
constexpr int kBaseHeight = 580;
constexpr std::array<float, 4> kScaleFactors { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

float getPlain(juce::AudioProcessorValueTreeState& st, const char* id, float defVal = 0.0f)
{
    return nbundle::dsp::loadFloat(st, id, defVal);
}

void setPlain(juce::AudioProcessorValueTreeState& st, const char* id, float val)
{
    nbundle::dsp::setParamPlain(st, id, val);
}

juce::String fmtSignedPct(double v)
{
    const int iv = static_cast<int>(std::round(v));
    if (iv > 0) return "+" + juce::String(iv) + "%";
    return juce::String(iv) + "%";
}

juce::String fmtMsBal(double v)
{
    const int iv = static_cast<int>(std::round(v));
    if (iv == 0) return "STEREO";
    if (iv < 0)  return "M " + juce::String(-iv) + "%";
    return "S " + juce::String(iv) + "%";
}

juce::String fmtPreHpf(double hz)
{
    return (hz <= 20.5) ? "OFF" : nbundle::fmtFreq(hz);
}

juce::String fmtPostLpf(double hz)
{
    return (hz >= 19950.0) ? "OFF" : nbundle::fmtFreq(hz);
}
} // namespace

// ============================================================================
// OLED Transfer Curve & Multiband Drive Visualizer
// ============================================================================
SatOledDisplay::SatOledDisplay(NSatAudioProcessor& proc) : processor(proc) {}

void SatOledDisplay::updateData(const NSat::MeterSnapshot& meters)
{
    snap = meters;
    for (int b = 0; b < 3; ++b)
    {
        const float target = meters.bandSatNorm[static_cast<size_t>(b)];
        float& sm = smoothBandSat[static_cast<size_t>(b)];
        sm = (target > sm) ? (sm * 0.45f + target * 0.55f) : (sm * 0.85f + target * 0.15f);
    }
    smoothInPk  = (meters.liveInPeak  > smoothInPk)  ? (smoothInPk  * 0.35f + meters.liveInPeak  * 0.65f) : (smoothInPk  * 0.85f + meters.liveInPeak  * 0.15f);
    smoothOutPk = (meters.liveOutPeak > smoothOutPk) ? (smoothOutPk * 0.35f + meters.liveOutPeak * 0.65f) : (smoothOutPk * 0.85f + meters.liveOutPeak * 0.15f);
    repaint();
}

void SatOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    auto& st = processor.getState();

    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.18f), bounds.getX(), bounds.getY(),
                                           kSurfaceWell.brighter(0.04f), bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle(bounds, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);

    const int modelIdx  = juce::jlimit(0, NSat::params::kModelCount - 1, nbundle::dsp::loadInt(st, NSat::params::model, 0));
    const bool mbOn     = nbundle::dsp::loadBool(st, NSat::params::multiband, true);
    const float lowXo   = getPlain(st, NSat::params::lowXover, 220.0f);
    const float highXo  = getPlain(st, NSat::params::highXover, 3200.0f);
    const float lowDrv  = getPlain(st, NSat::params::lowDrive, 32.0f) * 0.01f;
    const float midDrv  = getPlain(st, NSat::params::midDrive, 38.0f) * 0.01f;
    const float highDrv = getPlain(st, NSat::params::highDrive, 25.0f) * 0.01f;
    const float lowLvl  = getPlain(st, NSat::params::lowLevel, 0.0f);
    const float midLvl  = getPlain(st, NSat::params::midLevel, 0.0f);
    const float highLvl = getPlain(st, NSat::params::highLevel, 0.0f);
    const bool lowByp   = nbundle::dsp::loadBool(st, NSat::params::lowBypass, false);
    const bool midByp   = nbundle::dsp::loadBool(st, NSat::params::midBypass, false);
    const bool highByp  = nbundle::dsp::loadBool(st, NSat::params::highBypass, false);
    const bool lowSolo  = nbundle::dsp::loadBool(st, NSat::params::lowSolo, false);
    const bool midSolo  = nbundle::dsp::loadBool(st, NSat::params::midSolo, false);
    const bool highSolo = nbundle::dsp::loadBool(st, NSat::params::highSolo, false);
    const float biasN   = getPlain(st, NSat::params::bias, 12.0f) * 0.01f;
    const float sagPct  = getPlain(st, NSat::params::sag, 0.0f);
    const float envDrv  = getPlain(st, NSat::params::envDrive, 0.0f);
    const float wowPct  = getPlain(st, NSat::params::wowFlutter, 8.0f);
    const float toneDb  = getPlain(st, NSat::params::tone, 0.0f);
    const float msBal   = getPlain(st, NSat::params::msBalance, 0.0f);
    const float preHpf  = getPlain(st, NSat::params::preHpf, 20.0f);
    const float postLpf = getPlain(st, NSat::params::postLpf, 20000.0f);
    const std::array<int, 3> bandModels {
        nbundle::dsp::loadInt(st, NSat::params::lowModel, 0),
        nbundle::dsp::loadInt(st, NSat::params::midModel, 0),
        nbundle::dsp::loadInt(st, NSat::params::highModel, 0)
    };
    const int osIdx     = juce::jlimit(0, NSat::params::kOsCount - 1, nbundle::dsp::loadInt(st, NSat::params::oversampling, 1));

    auto inner = getLocalBounds().reduced(10, 8);
    auto leftArea = inner.removeFromLeft(316);
    inner.removeFromLeft(14);
    auto rightArea = inner;

    // Vertical divider
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawVerticalLine(leftArea.getRight() + 7, bounds.getY() + 10.0f, bounds.getBottom() - 10.0f);

    // ------------------------------------------------------------------------
    // LEFT PANEL: Nonlinear Transfer Curve
    // ------------------------------------------------------------------------
    {
        auto headerRow = leftArea.removeFromTop(18);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(kGold);
        g.drawText(juce::String("TRANSFER  |  ") + NSat::params::kModelNames[static_cast<size_t>(modelIdx)],
                   headerRow.removeFromLeft(205), juce::Justification::centredLeft);
        g.setColour(kTextMuted);
        g.drawText("BIAS " + fmtSignedPct(biasN * 100.0), headerRow, juce::Justification::centredRight);

        const auto plot = leftArea.reduced(4, 4).toFloat();
        const float cx = plot.getCentreX();
        const float cy = plot.getCentreY();

        // Subtle grid
        g.setColour(kCardBorder.withAlpha(0.35f));
        for (int i = 1; i <= 3; ++i)
        {
            const float fx = plot.getX() + plot.getWidth() * (0.25f * static_cast<float>(i));
            const float fy = plot.getY() + plot.getHeight() * (0.25f * static_cast<float>(i));
            g.drawVerticalLine(juce::roundToInt(fx), plot.getY(), plot.getBottom());
            g.drawHorizontalLine(juce::roundToInt(fy), plot.getX(), plot.getRight());
        }
        g.setColour(kBorderLight.withAlpha(0.55f));
        g.drawVerticalLine(juce::roundToInt(cx), plot.getY(), plot.getBottom());
        g.drawHorizontalLine(juce::roundToInt(cy), plot.getX(), plot.getRight());
        g.drawRoundedRectangle(plot, 4.0f, 1.0f);

        // Linear 1:1 reference diagonal
        g.setColour(kTextDim.withAlpha(0.45f));
        const float dashLens[2] { 3.0f, 3.0f };
        g.drawDashedLine({ plot.getX() + 2.0f, plot.getBottom() - 2.0f, plot.getRight() - 2.0f, plot.getY() + 2.0f },
                         dashLens, 2, 1.0f);

        // Representative drive for transfer curve display
        const float dispDrive = mbOn ? std::max({ lowDrv, midDrv, highDrv }) : midDrv;

        juce::Path curvePath;
        constexpr int kPts = 128;
        for (int i = 0; i <= kPts; ++i)
        {
            const double xNorm = -1.0 + 2.0 * (static_cast<double>(i) / static_cast<double>(kPts));
            const double yNorm = std::clamp(NSat::Processor::evalTransferCurve(modelIdx, xNorm, dispDrive, biasN), -1.0, 1.0);
            const float px = plot.getX() + static_cast<float>((xNorm + 1.0) * 0.5) * plot.getWidth();
            const float py = plot.getBottom() - static_cast<float>((yNorm + 1.0) * 0.5) * plot.getHeight();
            if (i == 0) curvePath.startNewSubPath(px, py);
            else        curvePath.lineTo(px, py);
        }

        // Glow + crisp gold stroke
        g.setColour(kGold.withAlpha(0.22f));
        g.strokePath(curvePath, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(kGoldBright);
        g.strokePath(curvePath, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Live operating excursion highlight on the transfer curve
        if (smoothInPk > 0.01f)
        {
            const double xPos = std::clamp(static_cast<double>(smoothInPk), 0.0, 1.0);
            const double yPos = std::clamp(NSat::Processor::evalTransferCurve(modelIdx, xPos, dispDrive, biasN), -1.0, 1.0);
            const float dotX = plot.getX() + static_cast<float>((xPos + 1.0) * 0.5) * plot.getWidth();
            const float dotY = plot.getBottom() - static_cast<float>((yPos + 1.0) * 0.5) * plot.getHeight();

            g.setColour(kCoral.withAlpha(0.32f));
            g.fillEllipse(dotX - 7.0f, dotY - 7.0f, 14.0f, 14.0f);
            g.setColour(kGoldBright);
            g.fillEllipse(dotX - 3.5f, dotY - 3.5f, 7.0f, 7.0f);
        }

        // Axis annotations
        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(kTextDim);
        g.drawText("+1", static_cast<int>(plot.getX()) + 4, static_cast<int>(plot.getY()) + 2, 20, 11, juce::Justification::centredLeft);
        g.drawText("-1", static_cast<int>(plot.getX()) + 4, static_cast<int>(plot.getBottom()) - 13, 20, 11, juce::Justification::centredLeft);
        g.drawText("IN", static_cast<int>(plot.getRight()) - 22, juce::roundToInt(cy) + 2, 18, 11, juce::Justification::centredRight);
    }

    // ------------------------------------------------------------------------
    // RIGHT PANEL: Multiband Crossover & Live Saturation Activity Visualizer
    // ------------------------------------------------------------------------
    {
        auto topRow = rightArea.removeFromTop(18);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(mbOn ? kGold : kCyan);
        g.drawText(mbOn ? "MULTIBAND LR4 CROSSOVER & SATURATION ACTIVITY" : "FULLBAND SATURATION MONITOR",
                   topRow.removeFromLeft(310), juce::Justification::centredLeft);

        // Compact telemetry pills on right of top row
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        juce::String telem = juce::String("OS ") + NSat::params::kOsNames[static_cast<size_t>(osIdx)]
            + "   |   SAG " + nbundle::fmtPct(sagPct)
            + "   |   TILT " + nbundle::fmtDb(toneDb)
            + "   |   " + fmtMsBal(msBal);
        if (std::abs(envDrv) > 0.5f)
            telem += "   |   DYN " + fmtSignedPct(envDrv);
        if (wowPct > 0.5f)
            telem += "   |   WOW " + nbundle::fmtPct(wowPct);
        g.setColour(kTextMuted);
        g.drawText(telem, topRow, juce::Justification::centredRight);

        auto freqAxisRow = rightArea.removeFromBottom(14);
        const auto plot = rightArea.reduced(2, 4).toFloat();

        auto freqToX = [&](float hz) -> float {
            const float f = juce::jlimit(20.0f, 20000.0f, hz);
            const float norm = std::log10(f / 20.0f) / 3.0f; // 20..20k = 3 decades
            return plot.getX() + norm * plot.getWidth();
        };

        // Background frequency grid
        const std::array<float, 9> gridFreqs { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 16000.0f };
        const std::array<const char*, 9> gridLabels { "50", "100", "200", "500", "1k", "2k", "5k", "10k", "16k" };
        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        for (size_t i = 0; i < gridFreqs.size(); ++i)
        {
            const float gx = freqToX(gridFreqs[i]);
            g.setColour(kCardBorder.withAlpha(0.32f));
            g.drawVerticalLine(juce::roundToInt(gx), plot.getY(), plot.getBottom());
            g.setColour(kTextDim);
            g.drawText(gridLabels[i], juce::roundToInt(gx) - 16, freqAxisRow.getY(), 32, 13, juce::Justification::centred);
        }

        // Horizontal reference lines (0%, 50%, 100% drive)
        for (int r = 1; r <= 3; ++r)
        {
            const float gy = plot.getY() + plot.getHeight() * (0.25f * static_cast<float>(r));
            g.setColour(kCardBorder.withAlpha(0.28f));
            g.drawHorizontalLine(juce::roundToInt(gy), plot.getX(), plot.getRight());
        }

        const float xLow  = freqToX(lowXo);
        const float xHigh = freqToX(highXo);

        const bool anySolo = mbOn && (lowSolo || midSolo || highSolo);
        const std::array<juce::Colour, 3> bandCols { kCoral, kGold, kSky };
        const std::array<float, 3> bandDrvs { lowDrv, midDrv, highDrv };
        const std::array<float, 3> bandLvls { lowLvl, midLvl, highLvl };
        const std::array<bool, 3> bandByps { lowByp, midByp, highByp };
        const std::array<bool, 3> bandSolos { lowSolo, midSolo, highSolo };
        const std::array<const char*, 3> bandNames { "LOW", "MID", "HIGH" };

        auto drawBandZone = [&](int idx, float x0, float x1)
        {
            const auto col = bandCols[static_cast<size_t>(idx)];
            const bool mutedBySolo = anySolo && !bandSolos[static_cast<size_t>(idx)];
            const bool bypassed = bandByps[static_cast<size_t>(idx)];
            const float zoneAlpha = mutedBySolo ? 0.18f : (bypassed ? 0.35f : 1.0f);

            const float drv = bandDrvs[static_cast<size_t>(idx)];
            const float sat = smoothBandSat[static_cast<size_t>(idx)];
            const float lvlOffset = juce::jlimit(-0.18f, 0.18f, bandLvls[static_cast<size_t>(idx)] / 36.0f);

            const float drvY = plot.getBottom() - juce::jlimit(0.06f, 0.94f, drv * 0.78f + 0.10f + lvlOffset) * plot.getHeight();
            const float satH = sat * plot.getHeight() * 0.85f;

            // Band drive area tint
            g.setGradientFill(juce::ColourGradient(col.withAlpha(0.18f * zoneAlpha), x0, drvY,
                                                   col.withAlpha(0.02f * zoneAlpha), x0, plot.getBottom(), false));
            g.fillRect(x0, drvY, std::max(1.0f, x1 - x0), plot.getBottom() - drvY);

            // Live harmonic saturation glow rising from bottom
            if (satH > 1.0f && !bypassed && !mutedBySolo)
            {
                g.setGradientFill(juce::ColourGradient(col.withAlpha(0.45f), x0, plot.getBottom() - satH,
                                                       col.withAlpha(0.08f), x0, plot.getBottom(), false));
                g.fillRect(x0 + 2.0f, plot.getBottom() - satH, std::max(1.0f, x1 - x0 - 4.0f), satH);
            }

            // Crisp top drive line
            g.setColour(col.withAlpha(0.90f * zoneAlpha));
            g.drawLine(x0 + 1.0f, drvY, x1 - 1.0f, drvY, 2.2f);

            // Band label + drive % + optional model override pill
            if (x1 - x0 > 56.0f)
            {
                g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
                g.setColour(col.withAlpha(0.95f * zoneAlpha));
                const int bm = bandModels[static_cast<size_t>(idx)];
                juce::String tag = juce::String(bandNames[static_cast<size_t>(idx)])
                    + (bypassed ? " [BYP]" : (" " + nbundle::fmtPct(drv * 100.0)));
                if (bm > 0 && bm < NSat::params::kBandModelCount && (x1 - x0) > 110.0f)
                    tag += juce::String(" | ") + NSat::params::kBandModelNames[static_cast<size_t>(bm)];
                g.drawText(tag, static_cast<int>(x0) + 4, static_cast<int>(plot.getY()) + 4,
                           static_cast<int>(x1 - x0) - 8, 13, juce::Justification::centred);
            }
        };

        if (mbOn)
        {
            drawBandZone(0, plot.getX(), xLow);
            drawBandZone(1, xLow, xHigh);
            drawBandZone(2, xHigh, plot.getRight());

            // Crossover vertical lines & frequency badges
            auto drawXoverLine = [&](float x, float hz, juce::Colour col)
            {
                g.setColour(col.withAlpha(0.85f));
                g.drawLine(x, plot.getY(), x, plot.getBottom(), 1.5f);

                const juce::String lbl = nbundle::fmtFreq(hz);
                const auto pill = juce::Rectangle<float>(x - 26.0f, plot.getBottom() - 18.0f, 52.0f, 15.0f);
                g.setColour(kBgHeader.withAlpha(0.92f));
                g.fillRoundedRectangle(pill, 3.0f);
                g.setColour(col.withAlpha(0.75f));
                g.drawRoundedRectangle(pill, 3.0f, 0.9f);
                g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
                g.setColour(kTextMain);
                g.drawText(lbl, pill, juce::Justification::centred);
            };

            drawXoverLine(xLow, lowXo, kCoral);
            drawXoverLine(xHigh, highXo, kSky);
        }
        else
        {
            drawBandZone(1, plot.getX(), plot.getRight());
        }

        // Subtle Pre-HPF / Post-LPF Tone Guard cutoff markers when active
        const float guardDash[2] { 3.0f, 3.0f };
        if (preHpf > 20.5f)
        {
            const float xHpf = freqToX(preHpf);
            g.setColour(kCyan.withAlpha(0.75f));
            g.drawDashedLine({ xHpf, plot.getY() + 2.0f, xHpf, plot.getBottom() - 2.0f }, guardDash, 2, 1.2f);
        }
        if (postLpf < 19950.0f)
        {
            const float xLpf = freqToX(postLpf);
            g.setColour(kSky.withAlpha(0.75f));
            g.drawDashedLine({ xLpf, plot.getY() + 2.0f, xLpf, plot.getBottom() - 2.0f }, guardDash, 2, 1.2f);
        }

        g.setColour(kBorderLight.withAlpha(0.55f));
        g.drawRoundedRectangle(plot, 4.0f, 1.0f);
    }
}

// ============================================================================
// Main Editor
// ============================================================================
NSatAudioProcessorEditor::NSatAudioProcessorEditor(NSatAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& st = processor.getState();

    // Header Bar
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    addAndMakeVisible(powerBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::power, powerBtn));

    prevPresetBtn.onClick = [this] {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() - 1 + n) % n);
            currentUserPresetPath.clear();
            updatePresetDisplay();
            refreshControlStates();
        }
    };
    nextPresetBtn.onClick = [this] {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() + 1) % n);
            currentUserPresetPath.clear();
            updatePresetDisplay();
            refreshControlStates();
        }
    };
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    presetDisplay.onClick = [this] {
        if (presetBrowser)
            presetBrowser->open();
    };

    addAndMakeVisible(prevPresetBtn);
    addAndMakeVisible(presetDisplay);
    addAndMakeVisible(nextPresetBtn);
    addAndMakeVisible(savePresetBtn);

    slotABtn.setClickingTogglesState(false);
    slotBBtn.setClickingTogglesState(false);
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true);  refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    deltaBtn.getProperties().set("accent", "42b8d4");
    autoGainBtn.getProperties().set("accent", "42c288");
    addAndMakeVisible(deltaBtn);
    addAndMakeVisible(autoGainBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::delta, deltaBtn));
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::autoGain, autoGainBtn));

    osBtn.getProperties().set("accent", "eab354");
    osBtn.onClick = [this] {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NSat::params::oversampling, 1);
        setPlain(processor.getState(), NSat::params::oversampling, static_cast<float>((cur + 1) % NSat::params::kOsCount));
        refreshControlStates();
    };
    addAndMakeVisible(osBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<SatOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Lower Deck: Model & Analog
    for (int i = 0; i < NSat::params::kModelCount; ++i)
    {
        auto& btn = modelBtns[static_cast<size_t>(i)];
        btn.setButtonText(NSat::params::kModelNames[static_cast<size_t>(i)]);
        btn.getProperties().set("accent", "eab354");
        btn.onClick = [this, i] {
            setPlain(processor.getState(), NSat::params::model, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    multibandBtn.getProperties().set("accent", "42c288");
    addAndMakeVisible(multibandBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::multiband, multibandBtn));

    auto bindKnob = [&](juce::Slider& s, const char* id, const juce::String& accent, bool bipolar, double defVal)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        addAndMakeVisible(s);
        sliderAttachments.push_back(std::make_unique<SliderAttachment>(st, id, s));
    };

    bindKnob(biasSlider,     NSat::params::bias,       "eab354", true,  12.0);
    bindKnob(sagSlider,      NSat::params::sag,        "e87b4a", false,  0.0);
    bindKnob(wowSlider,      NSat::params::wowFlutter, "c78cff", false,  8.0);
    bindKnob(envDriveSlider, NSat::params::envDrive,   "42c288", true,   0.0);
    bindKnob(toneSlider,     NSat::params::tone,       "4ea8e8", true,   0.0);
    bindKnob(msSlider,       NSat::params::msBalance,  "42b8d4", true,   0.0);

    // Low Band
    lowModelBtn.getProperties().set("accent", "e87b4a");
    lowModelBtn.onClick = [this] { showBandModelMenu(NSat::params::lowModel, lowModelBtn); };
    addAndMakeVisible(lowModelBtn);
    bindKnob(lowDriveSlider, NSat::params::lowDrive, "e87b4a", false,  32.0);
    bindKnob(lowLevelSlider, NSat::params::lowLevel, "e87b4a", true,    0.0);
    bindKnob(lowXoverSlider, NSat::params::lowXover, "e87b4a", false, 220.0);
    lowSoloBtn.getProperties().set("accent", "eab354");
    lowBypassBtn.getProperties().set("accent", "e05252");
    addAndMakeVisible(lowSoloBtn);
    addAndMakeVisible(lowBypassBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::lowSolo, lowSoloBtn));
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::lowBypass, lowBypassBtn));

    // Mid Band
    midModelBtn.getProperties().set("accent", "eab354");
    midModelBtn.onClick = [this] { showBandModelMenu(NSat::params::midModel, midModelBtn); };
    addAndMakeVisible(midModelBtn);
    bindKnob(midDriveSlider, NSat::params::midDrive, "eab354", false, 38.0);
    bindKnob(midLevelSlider, NSat::params::midLevel, "eab354", true,   0.0);
    midSoloBtn.getProperties().set("accent", "eab354");
    midBypassBtn.getProperties().set("accent", "e05252");
    addAndMakeVisible(midSoloBtn);
    addAndMakeVisible(midBypassBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::midSolo, midSoloBtn));
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::midBypass, midBypassBtn));

    // High Band
    highModelBtn.getProperties().set("accent", "4ea8e8");
    highModelBtn.onClick = [this] { showBandModelMenu(NSat::params::highModel, highModelBtn); };
    addAndMakeVisible(highModelBtn);
    bindKnob(highDriveSlider, NSat::params::highDrive, "4ea8e8", false,   25.0);
    bindKnob(highLevelSlider, NSat::params::highLevel, "4ea8e8", true,     0.0);
    bindKnob(highXoverSlider, NSat::params::highXover, "4ea8e8", false, 3200.0);
    highSoloBtn.getProperties().set("accent", "eab354");
    highBypassBtn.getProperties().set("accent", "e05252");
    addAndMakeVisible(highSoloBtn);
    addAndMakeVisible(highBypassBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::highSolo, highSoloBtn));
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(st, NSat::params::highBypass, highBypassBtn));

    // Master & Tone Guard
    bindKnob(preHpfSlider,  NSat::params::preHpf,  "42b8d4", false,    20.0);
    bindKnob(postLpfSlider, NSat::params::postLpf, "4ea8e8", false, 20000.0);
    bindKnob(mixSlider,     NSat::params::mix,     "42c288", false,   100.0);
    bindKnob(outputSlider,  NSat::params::output,  "42c288", true,      0.0);

    // Overlay Preset Browser (added last so it renders on top)
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName = "nSat";
        adapter.filePatterns = "*.nsatpreset;*.xml";
        adapter.getUserDirectory = [] { return getUserPresetDir(); };
        adapter.listPresets = []()
        {
            std::vector<nbundle::PresetEntry> out;
            for (int i = 0; i < static_cast<int>(NSat::presets::kFactoryPresets.size()); ++i)
            {
                const auto& fp = NSat::presets::kFactoryPresets[static_cast<size_t>(i)];
                nbundle::PresetEntry e;
                e.key = "factory:" + juce::String(i);
                e.name = fp.name;
                e.category = fp.category;
                e.isUser = false;
                e.factoryIndex = i;
                out.push_back(std::move(e));
            }
            const auto dir = getUserPresetDir();
            for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.nsatpreset;*.xml"))
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                e.name = f.getFileNameWithoutExtension();
                e.category = nbundle::PresetBrowser::kUserCategory;
                e.isUser = true;
                e.file = f;
                out.push_back(std::move(e));
            }
            return out;
        };
        adapter.getCurrentKey = [this]() -> juce::String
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
    const int savedScaleIdx = nbundle::nearestScaleIndex(nbundle::loadSavedUiScale("nSat", 1.0f), kScaleFactors);
    applyUiScale(savedScaleIdx, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NSatAudioProcessorEditor::~NSatAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NSatAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("Audio/Presets/nBundle Audio/nSat");
    dir.createDirectory();
    return dir;
}

void NSatAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = juce::jlimit(0, 3, newScaleIndex);
    const float sc = kScaleFactors[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    setScaleFactor(sc);
    setSize(kBaseWidth, kBaseHeight);
    if (persist)
        nbundle::saveUiScale("nSat", sc);
}

void NSatAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nSat Preset", getUserPresetDir(), "*.nsatpreset;*.xml");
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (file != juce::File())
            {
                if (!file.hasFileExtension("nsatpreset") && !file.hasFileExtension("xml"))
                    file = file.withFileExtension("nsatpreset");
                if (processor.savePresetToFile(file))
                {
                    currentUserPresetPath = file.getFullPathName();
                    updatePresetDisplay();
                    if (presetBrowser && presetBrowser->isVisible())
                        presetBrowser->refresh();
                }
            }
        });
}

void NSatAudioProcessorEditor::updatePresetDisplay()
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
        if (idx >= 0 && idx < static_cast<int>(NSat::presets::kFactoryPresets.size()))
            cat = nbundle::cleanCategoryName(NSat::presets::kFactoryPresets[static_cast<size_t>(idx)].category);
        presetDisplay.setContent("FACTORY", name, cat, nbundle::theme::kGold);
    }
}

void NSatAudioProcessorEditor::showBandModelMenu(const char* paramId, juce::TextButton& anchor)
{
    const int cur = juce::jlimit(0, NSat::params::kBandModelCount - 1,
                                 nbundle::dsp::loadInt(processor.getState(), paramId, 0));
    juce::PopupMenu menu;
    menu.setLookAndFeel(&lookAndFeel);
    for (int i = 0; i < NSat::params::kBandModelCount; ++i)
    {
        const juce::String label = (i == 0) ? "GLOBAL (Follow Main)" : NSat::params::kBandModelNames[static_cast<size_t>(i)];
        menu.addItem(i + 1, label, true, i == cur);
    }

    auto safeThis = juce::Component::SafePointer<NSatAudioProcessorEditor>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor).withMinimumWidth(anchor.getWidth()),
                       [safeThis, paramId](int res)
                       {
                           if (safeThis != nullptr && res > 0)
                           {
                               setPlain(safeThis->processor.getState(), paramId, static_cast<float>(res - 1));
                               safeThis->refreshControlStates();
                           }
                       });
}

void NSatAudioProcessorEditor::refreshControlStates()
{
    auto& st = processor.getState();

    const int modelIdx = juce::jlimit(0, NSat::params::kModelCount - 1, nbundle::dsp::loadInt(st, NSat::params::model, 0));
    for (int i = 0; i < NSat::params::kModelCount; ++i)
        modelBtns[static_cast<size_t>(i)].setToggleState(i == modelIdx, juce::dontSendNotification);

    const int osIdx = juce::jlimit(0, NSat::params::kOsCount - 1, nbundle::dsp::loadInt(st, NSat::params::oversampling, 1));
    osBtn.setButtonText(NSat::params::kOsNames[static_cast<size_t>(osIdx)]);

    auto updateBandModelBtn = [&](juce::TextButton& btn, const char* paramId)
    {
        const int bm = juce::jlimit(0, NSat::params::kBandModelCount - 1, nbundle::dsp::loadInt(st, paramId, 0));
        btn.setButtonText(bm == 0 ? "MODEL: GLOBAL"
                                  : (juce::String("MODEL: ") + NSat::params::kBandModelNames[static_cast<size_t>(bm)]));
        btn.setToggleState(bm != 0, juce::dontSendNotification);
    };
    updateBandModelBtn(lowModelBtn,  NSat::params::lowModel);
    updateBandModelBtn(midModelBtn,  NSat::params::midModel);
    updateBandModelBtn(highModelBtn, NSat::params::highModel);

    const bool mbOn = nbundle::dsp::loadBool(st, NSat::params::multiband, true);
    lowModelBtn.setEnabled(mbOn);
    lowDriveSlider.setEnabled(mbOn);
    lowLevelSlider.setEnabled(mbOn);
    lowXoverSlider.setEnabled(mbOn);
    lowSoloBtn.setEnabled(mbOn);
    lowBypassBtn.setEnabled(mbOn);

    highModelBtn.setEnabled(mbOn);
    highDriveSlider.setEnabled(mbOn);
    highLevelSlider.setEnabled(mbOn);
    highXoverSlider.setEnabled(mbOn);
    highSoloBtn.setEnabled(mbOn);
    highBypassBtn.setEnabled(mbOn);

    midSoloBtn.setEnabled(mbOn);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
}

void NSatAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();

    for (int b = 0; b < 3; ++b)
    {
        const float target = currentMeters.bandSatNorm[static_cast<size_t>(b)];
        float& sm = smoothCardSat[static_cast<size_t>(b)];
        sm = (target > sm) ? (sm * 0.45f + target * 0.55f) : (sm * 0.85f + target * 0.15f);
    }

    if (oledDisplay)
        oledDisplay->updateData(currentMeters);

    meterBridge.setLevels(currentMeters.inDbL, currentMeters.inDbR,
                          currentMeters.outDbL, currentMeters.outDbR,
                          currentMeters.satActivityDb, true);

    refreshControlStates();
    repaint(0, 290, getWidth(), getHeight() - 290);
}

void NSatAudioProcessorEditor::resized()
{
    // Header bar (height 48)
    const int hy = 11;
    const int hh = 26;

    powerBtn.setBounds(162, hy, 28, hh);
    prevPresetBtn.setBounds(198, hy, 22, hh);
    presetDisplay.setBounds(222, hy, 356, hh);
    nextPresetBtn.setBounds(580, hy, 22, hh);
    savePresetBtn.setBounds(606, hy, 48, hh);

    slotABtn.setBounds(668, hy, 24, hh);
    copyABBtn.setBounds(694, hy, 22, hh);
    slotBBtn.setBounds(718, hy, 26, hh);

    undoBtn.setBounds(756, hy, 46, hh);
    redoBtn.setBounds(804, hy, 46, hh);

    deltaBtn.setBounds(862, hy, 56, hh);
    autoGainBtn.setBounds(924, hy, 56, hh);
    osBtn.setBounds(986, hy, 46, hh);
    scaleBtn.setBounds(1038, hy, 50, hh);

    // Upper Deck (y = 58..282, h = 224)
    if (oledDisplay)
        oledDisplay->setBounds(12, 58, 964, 224);
    meterBridge.setBounds(986, 58, 102, 224);

    // Lower Deck Cards (y = 292..568, h = 276)
    modelCardRect  = { 12,  292, 296, 276 };
    lowCardRect    = { 318, 292, 186, 276 };
    midCardRect    = { 514, 292, 186, 276 };
    highCardRect   = { 710, 292, 186, 276 };
    masterCardRect = { 906, 292, 182, 276 };

    // Inside MODEL & ANALOG card
    {
        const int mx = modelCardRect.getX() + 10;
        const int bw = 66;
        const int bh = 24;
        const int gap = 4;

        // Row 1: TAPE 15, TAPE 30, TRIODE, PENTODE
        for (int i = 0; i < 4; ++i)
            modelBtns[static_cast<size_t>(i)].setBounds(mx + i * (bw + gap), modelCardRect.getY() + 30, bw, bh);

        // Row 2: XFMR, SOFT CLIP, HARD CLIP, 3-BAND
        for (int i = 0; i < 3; ++i)
            modelBtns[static_cast<size_t>(i + 4)].setBounds(mx + i * (bw + gap), modelCardRect.getY() + 58, bw, bh);
        multibandBtn.setBounds(mx + 3 * (bw + gap), modelCardRect.getY() + 58, bw, bh);

        // Analog Character Knobs: Row 1 (BIAS, SAG, WOW/FLUT), Row 2 (DYN DRIVE, TONE, M/S BAL)
        const int r1Y = modelCardRect.getY() + 112;
        const int r2Y = modelCardRect.getY() + 196;

        biasSlider.setBounds    (modelCardRect.getX() + 52  - 23, r1Y, 46, 46);
        sagSlider.setBounds     (modelCardRect.getX() + 148 - 23, r1Y, 46, 46);
        wowSlider.setBounds     (modelCardRect.getX() + 244 - 23, r1Y, 46, 46);

        envDriveSlider.setBounds(modelCardRect.getX() + 52  - 23, r2Y, 46, 46);
        toneSlider.setBounds    (modelCardRect.getX() + 148 - 23, r2Y, 46, 46);
        msSlider.setBounds      (modelCardRect.getX() + 244 - 23, r2Y, 46, 46);
    }

    // Inside LOW BAND card
    {
        const int cx = lowCardRect.getCentreX();
        lowSoloBtn.setBounds(lowCardRect.getRight() - 54, lowCardRect.getY() + 7, 22, 19);
        lowBypassBtn.setBounds(lowCardRect.getRight() - 29, lowCardRect.getY() + 7, 22, 19);
        lowModelBtn.setBounds(lowCardRect.getX() + 12, lowCardRect.getY() + 30, lowCardRect.getWidth() - 24, 19);

        lowDriveSlider.setBounds(cx - 28, lowCardRect.getY() + 68, 56, 56);
        lowLevelSlider.setBounds(lowCardRect.getX() + 22, lowCardRect.getY() + 164, 48, 48);
        lowXoverSlider.setBounds(lowCardRect.getRight() - 70, lowCardRect.getY() + 164, 48, 48);
    }

    // Inside MID BAND card
    {
        const int cx = midCardRect.getCentreX();
        midSoloBtn.setBounds(midCardRect.getRight() - 54, midCardRect.getY() + 7, 22, 19);
        midBypassBtn.setBounds(midCardRect.getRight() - 29, midCardRect.getY() + 7, 22, 19);
        midModelBtn.setBounds(midCardRect.getX() + 12, midCardRect.getY() + 30, midCardRect.getWidth() - 24, 19);

        midDriveSlider.setBounds(cx - 30, midCardRect.getY() + 66, 60, 60);
        midLevelSlider.setBounds(cx - 26, midCardRect.getY() + 162, 52, 52);
    }

    // Inside HIGH BAND card
    {
        const int cx = highCardRect.getCentreX();
        highSoloBtn.setBounds(highCardRect.getRight() - 54, highCardRect.getY() + 7, 22, 19);
        highBypassBtn.setBounds(highCardRect.getRight() - 29, highCardRect.getY() + 7, 22, 19);
        highModelBtn.setBounds(highCardRect.getX() + 12, highCardRect.getY() + 30, highCardRect.getWidth() - 24, 19);

        highDriveSlider.setBounds(cx - 28, highCardRect.getY() + 68, 56, 56);
        highLevelSlider.setBounds(highCardRect.getX() + 22, highCardRect.getY() + 164, 48, 48);
        highXoverSlider.setBounds(highCardRect.getRight() - 70, highCardRect.getY() + 164, 48, 48);
    }

    // Inside MASTER card (Tone Guard + Mix/Output)
    {
        const int col1X = masterCardRect.getX() + 48;
        const int col2X = masterCardRect.getX() + 134;
        preHpfSlider.setBounds (col1X - 23, masterCardRect.getY() + 46, 46, 46);
        postLpfSlider.setBounds(col2X - 23, masterCardRect.getY() + 46, 46, 46);

        mixSlider.setBounds    (col1X - 25, masterCardRect.getY() + 144, 50, 50);
        outputSlider.setBounds (col2X - 25, masterCardRect.getY() + 144, 50, 50);
    }

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds());
}

void NSatAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    auto& st = processor.getState();

    // Main obsidian chassis background
    g.fillAll(kBgObsidian);

    // Top Header Bar
    g.setColour(kBgHeader);
    g.fillRect(0, 0, getWidth(), 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(48, 0.0f, static_cast<float>(getWidth()));

    drawBrandBadge(g, { 12, 4, 144, 40 }, "nSat", "MULTIBAND SATURATOR");

    // Lower Deck Cards
    const bool mbOn = nbundle::dsp::loadBool(st, NSat::params::multiband, true);
    nbundle::drawCard(g, modelCardRect,  "MODEL & ANALOG", kGold);
    nbundle::drawCard(g, lowCardRect,    "LOW BAND",       kCoral);
    nbundle::drawCard(g, midCardRect,    mbOn ? "MID BAND" : "FULLBAND", kGold);
    nbundle::drawCard(g, highCardRect,   "HIGH BAND",      kSky);
    nbundle::drawCard(g, masterCardRect, "MASTER",         kEmerald);

    // Subtle dividers inside MODEL & ANALOG and MASTER
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawHorizontalLine(modelCardRect.getY() + 90,
                         static_cast<float>(modelCardRect.getX() + 10),
                         static_cast<float>(modelCardRect.getRight() - 10));
    g.drawHorizontalLine(masterCardRect.getY() + 116,
                         static_cast<float>(masterCardRect.getX() + 10),
                         static_cast<float>(masterCardRect.getRight() - 10));

    // Knob readouts: MODEL & ANALOG
    nbundle::drawKnobReadout(g, biasSlider,     "BIAS",      fmtSignedPct(biasSlider.getValue()));
    nbundle::drawKnobReadout(g, sagSlider,      "SAG",       nbundle::fmtPct(sagSlider.getValue()));
    nbundle::drawKnobReadout(g, wowSlider,      "WOW/FLUT",  nbundle::fmtPct(wowSlider.getValue()));
    nbundle::drawKnobReadout(g, envDriveSlider, "DYN DRIVE", fmtSignedPct(envDriveSlider.getValue()));
    nbundle::drawKnobReadout(g, toneSlider,     "TONE",      nbundle::fmtDb(toneSlider.getValue()));
    nbundle::drawKnobReadout(g, msSlider,       "M/S BAL",   fmtMsBal(msSlider.getValue()));

    // Knob readouts: LOW BAND
    nbundle::drawKnobReadout(g, lowDriveSlider, "DRIVE", nbundle::fmtPct(lowDriveSlider.getValue()));
    nbundle::drawKnobReadout(g, lowLevelSlider, "LEVEL", nbundle::fmtDb(lowLevelSlider.getValue()));
    nbundle::drawKnobReadout(g, lowXoverSlider, "XOVER", nbundle::fmtFreq(lowXoverSlider.getValue()));

    // Knob readouts: MID BAND
    nbundle::drawKnobReadout(g, midDriveSlider, "DRIVE", nbundle::fmtPct(midDriveSlider.getValue()));
    nbundle::drawKnobReadout(g, midLevelSlider, "LEVEL", nbundle::fmtDb(midLevelSlider.getValue()));

    // Knob readouts: HIGH BAND
    nbundle::drawKnobReadout(g, highDriveSlider, "DRIVE", nbundle::fmtPct(highDriveSlider.getValue()));
    nbundle::drawKnobReadout(g, highLevelSlider, "LEVEL", nbundle::fmtDb(highLevelSlider.getValue()));
    nbundle::drawKnobReadout(g, highXoverSlider, "XOVER", nbundle::fmtFreq(highXoverSlider.getValue()));

    // Knob readouts: MASTER & TONE GUARD
    nbundle::drawKnobReadout(g, preHpfSlider,  "PRE HPF",  fmtPreHpf(preHpfSlider.getValue()));
    nbundle::drawKnobReadout(g, postLpfSlider, "POST LPF", fmtPostLpf(postLpfSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,     "MIX",      nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider,  "OUTPUT",   nbundle::fmtDb(outputSlider.getValue()));

    // Per-band saturation activity LED bars at bottom of Low / Mid / High cards
    auto drawBandActivityBar = [&](const juce::Rectangle<int>& card, float satNorm, juce::Colour col, bool enabled)
    {
        const auto barRect = juce::Rectangle<float>(static_cast<float>(card.getX() + 14),
                                                    static_cast<float>(card.getBottom() - 24),
                                                    static_cast<float>(card.getWidth() - 28),
                                                    12.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(barRect, 3.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(barRect, 3.0f, 0.8f);

        constexpr int segs = 18;
        const float pad = 2.0f;
        const float sw = (barRect.getWidth() - pad * 2.0f) / static_cast<float>(segs);
        const int lit = enabled ? static_cast<int>(std::round(juce::jlimit(0.0f, 1.0f, satNorm) * segs)) : 0;
        for (int i = 0; i < segs; ++i)
        {
            const float sx = barRect.getX() + pad + static_cast<float>(i) * sw;
            g.setColour(i < lit ? col : col.withAlpha(0.10f));
            g.fillRoundedRectangle(sx + 0.5f, barRect.getY() + 2.0f, std::max(1.0f, sw - 1.5f), barRect.getHeight() - 4.0f, 1.0f);
        }
    };

    drawBandActivityBar(lowCardRect,  smoothCardSat[0], kCoral, mbOn && !lowBypassBtn.getToggleState());
    drawBandActivityBar(midCardRect,  smoothCardSat[1], kGold,  !midBypassBtn.getToggleState());
    drawBandActivityBar(highCardRect, smoothCardSat[2], kSky,   mbOn && !highBypassBtn.getToggleState());

    // Master Card bottom telemetry well (Auto-Gain trim + Latency)
    {
        const auto well = juce::Rectangle<float>(static_cast<float>(masterCardRect.getX() + 12),
                                                 static_cast<float>(masterCardRect.getBottom() - 32),
                                                 static_cast<float>(masterCardRect.getWidth() - 24),
                                                 22.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(well, 4.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(well, 4.0f, 0.8f);

        const bool autoOn = nbundle::dsp::loadBool(st, NSat::params::autoGain, true);
        const int lat = processor.getDsp().getLatencySamples();
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(autoOn ? kEmerald : kTextDim);
        g.drawText(autoOn ? ("AUTO " + nbundle::fmtDb(currentMeters.autoGainDb)) : "AUTO OFF",
                   well.toNearestInt().removeFromLeft(86).translated(6, 0), juce::Justification::centredLeft);
        g.setColour(kTextMuted);
        g.drawText(juce::String(lat) + " smp",
                   well.toNearestInt().removeFromRight(62).translated(-6, 0), juce::Justification::centredRight);
    }
}

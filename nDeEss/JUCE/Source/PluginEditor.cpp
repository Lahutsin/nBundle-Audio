#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1060;
constexpr int kBaseHeight = 540;
constexpr std::array<float, 4> kScaleFactors { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

constexpr float kMinPlotHz = 20.0f;
constexpr float kMaxPlotHz = 20000.0f;
} // namespace

// ============================================================================
// DeEssOledDisplay
// ============================================================================

DeEssOledDisplay::DeEssOledDisplay(NDeEssAudioProcessor& proc)
    : processor(proc)
{
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    setTooltip("Drag horizontally for Focus Frequency, vertically for Threshold; drag LOW/PRES/AIR nodes in Resonance/Spectral mode (double-click node to reset)");
}

DeEssOledDisplay::~DeEssOledDisplay()
{
    if (draggedSensParam != nullptr)   { draggedSensParam->endChangeGesture();   draggedSensParam = nullptr; }
    if (draggedFreqParam != nullptr)   { draggedFreqParam->endChangeGesture();   draggedFreqParam = nullptr; }
    if (draggedThreshParam != nullptr) { draggedThreshParam->endChangeGesture(); draggedThreshParam = nullptr; }
}

void DeEssOledDisplay::updateData(const NDeEss::MeterSnapshot& meters)
{
    latestMeters = meters;
    processor.getDspMutable().updateSpectrumOnUiThread(spectrum);
    repaint();
}

juce::Rectangle<float> DeEssOledDisplay::getPlotArea() const noexcept
{
    const auto b = getLocalBounds().toFloat();
    return juce::Rectangle<float>(b.getX() + 14.0f, b.getY() + 34.0f,
                                  b.getWidth() - 52.0f, b.getHeight() - 56.0f);
}

float DeEssOledDisplay::freqToX(float hz, const juce::Rectangle<float>& plot) const noexcept
{
    const float clamped = std::clamp(hz, kMinPlotHz, kMaxPlotHz);
    const float norm = std::log(clamped / kMinPlotHz) / std::log(kMaxPlotHz / kMinPlotHz);
    return plot.getX() + norm * plot.getWidth();
}

float DeEssOledDisplay::xToFreq(float x, const juce::Rectangle<float>& plot) const noexcept
{
    const float norm = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return kMinPlotHz * std::pow(kMaxPlotHz / kMinPlotHz, norm);
}

float DeEssOledDisplay::sensDbToY(float db, const juce::Rectangle<float>& plot) const noexcept
{
    const float clamped = std::clamp(db, -12.0f, 12.0f);
    const float usableHalf = std::max(10.0f, plot.getHeight() * 0.5f - 18.0f);
    return plot.getCentreY() - (clamped / 12.0f) * usableHalf;
}

float DeEssOledDisplay::yToSensDb(float y, const juce::Rectangle<float>& plot) const noexcept
{
    const float usableHalf = std::max(10.0f, plot.getHeight() * 0.5f - 18.0f);
    return std::clamp(((plot.getCentreY() - y) / usableHalf) * 12.0f, -12.0f, 12.0f);
}

int DeEssOledDisplay::hitTestSensNode(juce::Point<float> pos, const juce::Rectangle<float>& plot) const noexcept
{
    auto& state = processor.getState();
    const int mode = std::clamp(nbundle::dsp::loadInt(state, NDeEss::params::mode, 0), 0, NDeEss::params::kModeCount - 1);
    if (mode != NDeEss::params::kResonance && mode != NDeEss::params::kSpectral)
        return -1;

    constexpr std::array<float, 3> kNodeFreqs {
        static_cast<float>(NDeEss::params::kSensFreqLowHz),
        static_cast<float>(NDeEss::params::kSensFreqMidHz),
        static_cast<float>(NDeEss::params::kSensFreqHighHz)
    };
    const std::array<float, 3> vals {
        nbundle::dsp::loadFloat(state, NDeEss::params::sensLow,  0.0f),
        nbundle::dsp::loadFloat(state, NDeEss::params::sensMid,  0.0f),
        nbundle::dsp::loadFloat(state, NDeEss::params::sensHigh, 0.0f)
    };

    int best = -1;
    float bestDist = 14.0f;
    for (int i = 0; i < 3; ++i)
    {
        const float nx = freqToX(kNodeFreqs[static_cast<size_t>(i)], plot);
        const float ny = sensDbToY(vals[static_cast<size_t>(i)], plot);
        const float d = pos.getDistanceFrom(juce::Point<float>(nx, ny));
        if (d < bestDist)
        {
            bestDist = d;
            best = i;
        }
    }
    return best;
}

void DeEssOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const int hit = hitTestSensNode(e.position, getPlotArea());
    if (hit != hoveredSensNode)
    {
        hoveredSensNode = hit;
        setMouseCursor(hit >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::CrosshairCursor);
        repaint();
    }
}

void DeEssOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    activeDragSensNode = hitTestSensNode(e.position, plot);
    if (activeDragSensNode >= 0)
    {
        static constexpr std::array<const char*, 3> kSensIds {
            NDeEss::params::sensLow, NDeEss::params::sensMid, NDeEss::params::sensHigh
        };
        draggedSensParam = processor.getState().getParameter(kSensIds[static_cast<size_t>(activeDragSensNode)]);
        if (draggedSensParam != nullptr)
            draggedSensParam->beginChangeGesture();
        hoveredSensNode = activeDragSensNode;
        repaint();
        return;
    }

    draggedFreqParam = processor.getState().getParameter(NDeEss::params::freq);
    draggedThreshParam = processor.getState().getParameter(NDeEss::params::threshold);
    if (draggedFreqParam != nullptr)   draggedFreqParam->beginChangeGesture();
    if (draggedThreshParam != nullptr) draggedThreshParam->beginChangeGesture();

    dragStartThresh = nbundle::dsp::loadFloat(processor.getState(), NDeEss::params::threshold, -20.0f);
    dragStartY = e.position.y;
    mouseDrag(e);
}

void DeEssOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    if (activeDragSensNode >= 0)
    {
        static constexpr std::array<const char*, 3> kSensIds {
            NDeEss::params::sensLow, NDeEss::params::sensMid, NDeEss::params::sensHigh
        };
        const float newDb = std::round(yToSensDb(e.position.y, plot) * 10.0f) * 0.1f;
        nbundle::dsp::setParamPlain(processor.getState(), kSensIds[static_cast<size_t>(activeDragSensNode)], newDb);
        repaint();
        return;
    }

    if (!plot.contains(e.position.x, plot.getCentreY()) && !e.mouseWasDraggedSinceMouseDown())
        return;

    const float newFreq = std::clamp(xToFreq(e.position.x, plot), 1500.0f, 14000.0f);
    nbundle::dsp::setParamPlain(processor.getState(), NDeEss::params::freq, newFreq);

    if (e.mods.isShiftDown() || std::abs(e.position.y - dragStartY) > 6.0f)
    {
        const float dy = (e.position.y - dragStartY) * 0.16f;
        const float newThresh = std::clamp(dragStartThresh - dy, -48.0f, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NDeEss::params::threshold, newThresh);
    }
}

void DeEssOledDisplay::mouseUp(const juce::MouseEvent&)
{
    if (draggedSensParam != nullptr)
    {
        draggedSensParam->endChangeGesture();
        draggedSensParam = nullptr;
    }
    if (draggedFreqParam != nullptr)
    {
        draggedFreqParam->endChangeGesture();
        draggedFreqParam = nullptr;
    }
    if (draggedThreshParam != nullptr)
    {
        draggedThreshParam->endChangeGesture();
        draggedThreshParam = nullptr;
    }
    if (activeDragSensNode >= 0)
    {
        activeDragSensNode = -1;
        repaint();
    }
}

void DeEssOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    const int hit = hitTestSensNode(e.position, getPlotArea());
    if (hit >= 0)
    {
        static constexpr std::array<const char*, 3> kSensIds {
            NDeEss::params::sensLow, NDeEss::params::sensMid, NDeEss::params::sensHigh
        };
        if (auto* p = processor.getState().getParameter(kSensIds[static_cast<size_t>(hit)]))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(0.0f));
            p->endChangeGesture();
        }
        repaint();
    }
}

void DeEssOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;

    const auto b = getLocalBounds().toFloat();
    nbundle::theme::drawOledFrame(g, b, kGold, 7.0f);

    auto& state = processor.getState();
    const int mode       = std::clamp(nbundle::dsp::loadInt(state, NDeEss::params::mode, 0), 0, NDeEss::params::kModeCount - 1);
    const int chMode     = std::clamp(nbundle::dsp::loadInt(state, NDeEss::params::channelMode, 0), 0, NDeEss::params::kChCount - 1);
    const float freqHz   = nbundle::dsp::loadFloat(state, NDeEss::params::freq, 6500.0f);
    const float widthQ   = nbundle::dsp::loadFloat(state, NDeEss::params::width, 1.6f);
    const float maxRange = nbundle::dsp::loadFloat(state, NDeEss::params::range, 12.0f);
    const bool relOn     = nbundle::dsp::loadBool(state, NDeEss::params::relative, true);
    const bool deltaOn   = nbundle::dsp::loadBool(state, NDeEss::params::delta, false);
    const bool scListen  = nbundle::dsp::loadBool(state, NDeEss::params::scListen, false);
    const bool extScOn   = nbundle::dsp::loadBool(state, NDeEss::params::extSc, false);
    const bool bypassed  = nbundle::dsp::loadBool(state, NDeEss::params::bypass, false);

    // ---- Top HUD Bar inside OLED ----
    auto drawPill = [&](float x, float y, const juce::String& text, juce::Colour col) -> float
    {
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        const float w = static_cast<float>(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), text)) + 14.0f;
        const juce::Rectangle<float> r(x, y, w, 17.0f);
        g.setColour(col.withAlpha(0.16f));
        g.fillRoundedRectangle(r, 3.5f);
        g.setColour(col.withAlpha(0.55f));
        g.drawRoundedRectangle(r, 3.5f, 0.8f);
        g.setColour(col.brighter(0.20f));
        g.drawText(text, r, juce::Justification::centred);
        return x + w + 6.0f;
    };

    float pillX = 12.0f;
    const juce::String modeLabel = (mode == NDeEss::params::kSpectral)
        ? "SPECTRAL 513-BIN"
        : (mode == NDeEss::params::kResonance)
            ? "RESONANCE 16-BAND"
            : juce::String(NDeEss::params::kModeNames[static_cast<size_t>(mode)]);
    pillX = drawPill(pillX, 9.0f, modeLabel, bypassed ? kTextDim : (mode == NDeEss::params::kSpectral ? kSky : kGold));

    if (chMode != NDeEss::params::kChStereo)
        pillX = drawPill(pillX, 9.0f, NDeEss::params::kChannelModeNames[static_cast<size_t>(chMode)], kGoldBright);

    const juce::String relLabel = relOn
        ? (mode == NDeEss::params::kVocal ? "VOICED GUARD" : "AUTO RELATIVE")
        : "ABSOLUTE THRESH";
    pillX = drawPill(pillX, 9.0f, relLabel, relOn ? kSky : kTextMuted);

    if (extScOn)
        pillX = drawPill(pillX, 9.0f, "EXT SC", kSky);
    if (scListen)
        pillX = drawPill(pillX, 9.0f, "SC LISTEN", kGoldBright);
    else if (deltaOn)
        pillX = drawPill(pillX, 9.0f, "DELTA LISTEN", kCoral);

    // Top-right telemetry readouts
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("FOCUS " + nbundle::fmtFreq(freqHz) + "   |   MAX " + juce::String(maxRange, 1) + " dB",
               static_cast<int>(b.getWidth()) - 310, 9, 195, 17, juce::Justification::centredRight);

    const juce::String grTxt = "GR -" + juce::String(latestMeters.currentGrDb, 1) + " dB";
    g.setColour(latestMeters.currentGrDb > 0.3f ? kAmber : kTextMuted);
    g.drawText(grTxt, static_cast<int>(b.getWidth()) - 108, 9, 96, 17, juce::Justification::centredRight);

    // ---- Plot Area ----
    const auto plot = getPlotArea();

    // Subtle plot background
    g.setColour(juce::Colour(0xff080a0e));
    g.fillRoundedRectangle(plot, 4.0f);

    // Focus Band Highlight Region
    {
        float x1 = plot.getX();
        float x2 = plot.getRight();

        if (mode == NDeEss::params::kSplit || mode == NDeEss::params::kMaster)
        {
            x1 = freqToX(freqHz, plot);
            x2 = plot.getRight();
        }
        else if (mode == NDeEss::params::kResonance || mode == NDeEss::params::kSpectral)
        {
            const float halfOct = std::clamp(1.22f / std::sqrt(std::max(0.4f, widthQ)), 0.30f, 1.55f);
            x1 = freqToX(freqHz * std::pow(2.0f, -halfOct), plot);
            x2 = freqToX(freqHz * std::pow(2.0f,  halfOct), plot);
        }
        else
        {
            const float bwOct = std::clamp(1.1f / std::max(0.4f, widthQ), 0.15f, 1.4f);
            x1 = freqToX(freqHz * std::pow(2.0f, -0.5f * bwOct), plot);
            x2 = freqToX(freqHz * std::pow(2.0f,  0.5f * bwOct), plot);
        }

        const juce::Colour bandCol = bypassed ? kTextDim
            : ((mode == NDeEss::params::kResonance || mode == NDeEss::params::kSpectral) ? kSky : kGold);
        g.setGradientFill(juce::ColourGradient(bandCol.withAlpha(0.11f), x1, plot.getY(),
                                               bandCol.withAlpha(0.03f), x1, plot.getBottom(), false));
        g.fillRect(x1, plot.getY(), std::max(4.0f, x2 - x1), plot.getHeight());

        // Center focus frequency dashed line
        const float cx = freqToX(freqHz, plot);
        g.setColour(bandCol.withAlpha(0.45f));
        const float dashes[2] = { 3.0f, 3.0f };
        g.drawDashedLine(juce::Line<float>(cx, plot.getY(), cx, plot.getBottom()), dashes, 2, 1.0f);
    }

    // Frequency Gridlines & Labels
    constexpr std::array<float, 9> kGridFreqs { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 16000.0f };
    constexpr std::array<const char*, 9> kGridLabels { "50", "100", "200", "500", "1k", "2k", "5k", "10k", "16k" };
    g.setFont(juce::Font(juce::FontOptions(8.5f)));
    for (size_t i = 0; i < kGridFreqs.size(); ++i)
    {
        const float gx = freqToX(kGridFreqs[i], plot);
        g.setColour(kCardBorder.withAlpha(0.55f));
        g.drawVerticalLine(juce::roundToInt(gx), plot.getY(), plot.getBottom());
        g.setColour(kTextDim);
        g.drawText(kGridLabels[i], juce::roundToInt(gx) - 16, juce::roundToInt(plot.getBottom()) + 3, 32, 12,
                   juce::Justification::centred);
    }

    // Horizontal GR / dB Gridlines (0, -6, -12, -18, -24 dB)
    constexpr std::array<int, 5> kGrTicks { 0, -6, -12, -18, -24 };
    for (int i = 0; i < 5; ++i)
    {
        const float norm = static_cast<float>(i) / 4.0f;
        const float gy = plot.getY() + norm * plot.getHeight();
        g.setColour(i == 0 ? kBorderLight.withAlpha(0.65f) : kCardBorder.withAlpha(0.50f));
        g.drawHorizontalLine(juce::roundToInt(gy), plot.getX(), plot.getRight());
        g.setColour(i == 0 ? kTextMuted : kAmber.withAlpha(0.68f));
        g.drawText(juce::String(kGrTicks[static_cast<size_t>(i)]) + " dB",
                   juce::roundToInt(plot.getRight()) + 4, juce::roundToInt(gy) - 6, 32, 12,
                   juce::Justification::centredLeft);
    }

    // Clip curves to plot area
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(plot.toNearestInt());

        auto specDbToY = [&](float db) -> float
        {
            const float norm = std::clamp((db + 72.0f) / 72.0f, 0.0f, 1.0f);
            return plot.getBottom() - norm * plot.getHeight();
        };

        auto grDbToY = [&](float grDbNeg) -> float
        {
            const float norm = std::clamp(-grDbNeg / 24.0f, 0.0f, 1.0f);
            return plot.getY() + norm * plot.getHeight();
        };

        // 1. Pre-processing FFT Spectrum (cool slate-blue)
        juce::Path preStroke, preFill;
        for (int i = 0; i < NDeEss::kSpectrumBins; ++i)
        {
            const float x = freqToX(NDeEss::Processor::binIndexToFreq(i), plot);
            const float y = specDbToY(spectrum.preDb[static_cast<size_t>(i)]);
            if (i == 0)
            {
                preStroke.startNewSubPath(x, y);
                preFill.startNewSubPath(x, plot.getBottom());
                preFill.lineTo(x, y);
            }
            else
            {
                preStroke.lineTo(x, y);
                preFill.lineTo(x, y);
            }
        }
        preFill.lineTo(plot.getRight(), plot.getBottom());
        preFill.closeSubPath();

        g.setColour(kSky.withAlpha(0.11f));
        g.fillPath(preFill);
        g.setColour(kSky.withAlpha(0.45f));
        g.strokePath(preStroke, juce::PathStrokeType(1.1f));

        // 2. Post-processing FFT Spectrum (crisp off-white / champagne)
        juce::Path postStroke, postFill;
        for (int i = 0; i < NDeEss::kSpectrumBins; ++i)
        {
            const float x = freqToX(NDeEss::Processor::binIndexToFreq(i), plot);
            const float y = specDbToY(spectrum.postDb[static_cast<size_t>(i)]);
            if (i == 0)
            {
                postStroke.startNewSubPath(x, y);
                postFill.startNewSubPath(x, plot.getBottom());
                postFill.lineTo(x, y);
            }
            else
            {
                postStroke.lineTo(x, y);
                postFill.lineTo(x, y);
            }
        }
        postFill.lineTo(plot.getRight(), plot.getBottom());
        postFill.closeSubPath();

        g.setColour(kGold.withAlpha(0.08f));
        g.fillPath(postFill);
        g.setColour(kTextMain.withAlpha(0.72f));
        g.strokePath(postStroke, juce::PathStrokeType(1.3f));

        // 3. Live Dynamic Attenuation Curve (anchored at 0 dB top line, dipping in amber/gold)
        juce::Path grStroke, grFill;
        for (int i = 0; i < NDeEss::kSpectrumBins; ++i)
        {
            const float x = freqToX(NDeEss::Processor::binIndexToFreq(i), plot);
            const float y = grDbToY(spectrum.grCurveDb[static_cast<size_t>(i)]);
            if (i == 0)
            {
                grStroke.startNewSubPath(x, y);
                grFill.startNewSubPath(x, plot.getY());
                grFill.lineTo(x, y);
            }
            else
            {
                grStroke.lineTo(x, y);
                grFill.lineTo(x, y);
            }
        }
        grFill.lineTo(plot.getRight(), plot.getY());
        grFill.closeSubPath();

        g.setGradientFill(juce::ColourGradient(kAmber.withAlpha(0.32f), plot.getX(), plot.getY(),
                                               kCoral.withAlpha(0.14f), plot.getX(), plot.getBottom(), false));
        g.fillPath(grFill);
        nbundle::theme::drawGlowingPath(g, grStroke, bypassed ? kTextDim : kGoldBright, 2.2f, 0.22f);

        // 4. In Resonance mode, draw the 16 dynamic notch markers
        if (mode == NDeEss::params::kResonance && !bypassed)
        {
            for (int r = 0; r < NDeEss::kResonanceBands; ++r)
            {
                const float rx = freqToX(spectrum.bandFreqsHz[static_cast<size_t>(r)], plot);
                const float rGr = spectrum.bandGrDb[static_cast<size_t>(r)];
                const float ry = grDbToY(-rGr);

                g.setColour(kAmber.withAlpha(rGr > 0.25f ? 0.55f : 0.18f));
                g.drawLine(rx, plot.getY(), rx, ry, 1.0f);

                const float dotR = (rGr > 0.4f) ? 3.2f : 2.0f;
                g.setColour(rGr > 0.4f ? kGoldBright : kTextMuted.withAlpha(0.45f));
                g.fillEllipse(rx - dotR, ry - dotR, dotR * 2.0f, dotR * 2.0f);
            }
        }

        // 5. Interactive 3-Node Sensitivity Weighting Curve (visible in RESONANCE & SPECTRAL modes)
        if (mode == NDeEss::params::kResonance || mode == NDeEss::params::kSpectral)
        {
            const float sLow  = nbundle::dsp::loadFloat(state, NDeEss::params::sensLow,  0.0f);
            const float sMid  = nbundle::dsp::loadFloat(state, NDeEss::params::sensMid,  0.0f);
            const float sHigh = nbundle::dsp::loadFloat(state, NDeEss::params::sensHigh, 0.0f);
            const bool anyTilted = (std::abs(sLow) > 0.05f || std::abs(sMid) > 0.05f || std::abs(sHigh) > 0.05f);
            const float zeroY = sensDbToY(0.0f, plot);

            // Subtle 0 dB center reference line
            g.setColour((anyTilted || hoveredSensNode >= 0) ? kSky.withAlpha(0.24f) : kTextDim.withAlpha(0.16f));
            const float sDash[2] = { 2.0f, 4.0f };
            g.drawDashedLine(juce::Line<float>(plot.getX(), zeroY, plot.getRight(), zeroY), sDash, 2, 0.9f);

            // Sensitivity curve stroke & soft fill
            juce::Path sensStroke, sensFill;
            constexpr int kSensSteps = 96;
            for (int i = 0; i <= kSensSteps; ++i)
            {
                const float norm = static_cast<float>(i) / static_cast<float>(kSensSteps);
                const float x = plot.getX() + norm * plot.getWidth();
                const float hz = xToFreq(x, plot);
                const float db = static_cast<float>(NDeEss::Processor::evalSensitivityDb(hz, sLow, sMid, sHigh));
                const float y = sensDbToY(db, plot);
                if (i == 0)
                {
                    sensStroke.startNewSubPath(x, y);
                    sensFill.startNewSubPath(x, zeroY);
                    sensFill.lineTo(x, y);
                }
                else
                {
                    sensStroke.lineTo(x, y);
                    sensFill.lineTo(x, y);
                }
            }
            sensFill.lineTo(plot.getRight(), zeroY);
            sensFill.closeSubPath();

            const juce::Colour sensCol = bypassed ? kTextDim : (mode == NDeEss::params::kSpectral ? kSky : kGold);
            if (anyTilted)
            {
                g.setColour(sensCol.withAlpha(0.11f));
                g.fillPath(sensFill);
            }
            g.setColour(sensCol.withAlpha(anyTilted ? 0.80f : 0.42f));
            g.strokePath(sensStroke, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // 3 Draggable Nodes (Low-Mid 1.5k, Presence 5k, Air 11k)
            constexpr std::array<float, 3> kNodeFreqs {
                static_cast<float>(NDeEss::params::kSensFreqLowHz),
                static_cast<float>(NDeEss::params::kSensFreqMidHz),
                static_cast<float>(NDeEss::params::kSensFreqHighHz)
            };
            constexpr std::array<const char*, 3> kNodeNames { "LOW", "PRES", "AIR" };
            const std::array<float, 3> nodeVals { sLow, sMid, sHigh };

            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            for (int n = 0; n < 3; ++n)
            {
                const float nx = freqToX(kNodeFreqs[static_cast<size_t>(n)], plot);
                const float ny = sensDbToY(nodeVals[static_cast<size_t>(n)], plot);
                const bool isHot = (activeDragSensNode == n || hoveredSensNode == n);
                const bool isNonZero = std::abs(nodeVals[static_cast<size_t>(n)]) > 0.05f;
                const juce::Colour nodeCol = bypassed ? kTextDim : (n == 1 ? kGoldBright : kSky);

                const float r = isHot ? 6.5f : 5.2f;
                if (isHot || isNonZero)
                {
                    g.setColour(nodeCol.withAlpha(isHot ? 0.30f : 0.16f));
                    g.fillEllipse(nx - r - 3.5f, ny - r - 3.5f, (r + 3.5f) * 2.0f, (r + 3.5f) * 2.0f);
                }

                g.setColour(juce::Colour(0xff0b0e14));
                g.fillEllipse(nx - r, ny - r, r * 2.0f, r * 2.0f);
                g.setColour(nodeCol.withAlpha(isHot ? 1.0f : (isNonZero ? 0.92f : 0.72f)));
                g.drawEllipse(nx - r, ny - r, r * 2.0f, r * 2.0f, isHot ? 2.0f : 1.5f);

                g.setColour(nodeCol.brighter(0.25f));
                g.fillEllipse(nx - 1.8f, ny - 1.8f, 3.6f, 3.6f);

                juce::String tag(kNodeNames[static_cast<size_t>(n)]);
                if (isHot || isNonZero)
                {
                    const float v = nodeVals[static_cast<size_t>(n)];
                    tag += (v >= 0.0f ? " +" : " ") + juce::String(v, 1);
                }
                const float labelY = (ny < plot.getY() + 24.0f) ? (ny + r + 2.0f) : (ny - r - 13.0f);
                g.setColour(isHot ? kTextMain : nodeCol.withAlpha(0.85f));
                g.drawText(tag, juce::roundToInt(nx - 30.0f), juce::roundToInt(labelY), 60, 11,
                           juce::Justification::centred);
            }
        }
    }

    // Subtle plot border
    g.setColour(kCardBorder.withAlpha(0.85f));
    g.drawRoundedRectangle(plot, 4.0f, 1.0f);

    // Bottom-left legend (fits cleanly left of 50 Hz tick at x ~ 125)
    g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
    g.setColour(kSky.withAlpha(0.75f));
    g.drawText("PRE", 14, juce::roundToInt(b.getBottom()) - 18, 22, 12, juce::Justification::centredLeft);
    g.setColour(kTextMain.withAlpha(0.80f));
    g.drawText("POST", 38, juce::roundToInt(b.getBottom()) - 18, 26, 12, juce::Justification::centredLeft);
    g.setColour(kGoldBright);
    g.drawText("ATTEN", 66, juce::roundToInt(b.getBottom()) - 18, 30, 12, juce::Justification::centredLeft);
    if (mode == NDeEss::params::kResonance || mode == NDeEss::params::kSpectral)
    {
        g.setColour(kSky);
        g.drawText("SENS", 98, juce::roundToInt(b.getBottom()) - 18, 26, 12, juce::Justification::centredLeft);
    }
}

// ============================================================================
// NDeEssAudioProcessorEditor
// ============================================================================

NDeEssAudioProcessorEditor::NDeEssAudioProcessorEditor(NDeEssAudioProcessor& p)
    : AudioProcessorEditor(&p)
    , processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& state = processor.getState();

    // ---- Header Controls ----
    powerBtn.setClickingTogglesState(true);
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "eab354");
    powerBtn.setToggleState(!nbundle::dsp::loadBool(state, NDeEss::params::bypass, false), juce::dontSendNotification);
    powerBtn.onClick = [this]
    {
        nbundle::dsp::setParamPlain(processor.getState(), NDeEss::params::bypass,
                                    powerBtn.getToggleState() ? 0.0f : 1.0f);
    };
    addAndMakeVisible(powerBtn);

    prevPresetBtn.onClick = [this]
    {
        if (presetBrowser) presetBrowser->step(-1);
    };
    addAndMakeVisible(prevPresetBtn);

    nextPresetBtn.onClick = [this]
    {
        if (presetBrowser) presetBrowser->step(1);
    };
    addAndMakeVisible(nextPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.getProperties().set("accent", "eab354");
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    // A/B Compare
    slotABtn.setClickingTogglesState(false);
    slotABtn.getProperties().set("accent", "eab354");
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    addAndMakeVisible(slotABtn);

    copyABBtn.setTooltip("Copy active A/B slot to inactive slot");
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(copyABBtn);

    slotBBtn.setClickingTogglesState(false);
    slotBBtn.getProperties().set("accent", "eab354");
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); };
    addAndMakeVisible(undoBtn);
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); };
    addAndMakeVisible(redoBtn);

    extScBtn.getProperties().set("accent", "4ea8e8");
    extScBtn.setTooltip("Key detector from optional stereo external sidechain input");
    addAndMakeVisible(extScBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, NDeEss::params::extSc, extScBtn));

    scListenBtn.getProperties().set("accent", "eab354");
    scListenBtn.getProperties().set("solidOn", true);
    scListenBtn.setTooltip("Audition detector bandpass signal to sweep Frequency & Width");
    addAndMakeVisible(scListenBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, NDeEss::params::scListen, scListenBtn));

    deltaBtn.getProperties().set("accent", "e87b4a");
    deltaBtn.getProperties().set("solidOn", true);
    deltaBtn.setTooltip("Audition only the removed sibilance & resonances");
    addAndMakeVisible(deltaBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, NDeEss::params::delta, deltaBtn));

    autoBtn.getProperties().set("accent", "4ea8e8");
    autoBtn.setTooltip("Relative/Auto Threshold with Voiced/Sibilance formant guard in VOCAL mode");
    addAndMakeVisible(autoBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, NDeEss::params::relative, autoBtn));

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % static_cast<int>(kScaleFactors.size()), true); };
    addAndMakeVisible(scaleBtn);

    // ---- Upper Deck ----
    oledDisplay = std::make_unique<DeEssOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // ---- Lower Deck: Mode Buttons ----
    for (int m = 0; m < NDeEss::params::kModeCount; ++m)
    {
        auto& btn = modeBtns[static_cast<size_t>(m)];
        btn.setButtonText(NDeEss::params::kModeShortNames[static_cast<size_t>(m)]);
        btn.getProperties().set("accent", (m == NDeEss::params::kResonance || m == NDeEss::params::kSpectral) ? "4ea8e8" : "eab354");
        btn.getProperties().set("solidOn", true);
        btn.onClick = [this, m]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NDeEss::params::mode, static_cast<float>(m));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    // ---- Lower Deck: Channel Mode Buttons (STEREO / MID / SIDE / DUAL) ----
    for (int c = 0; c < NDeEss::params::kChCount; ++c)
    {
        auto& btn = chModeBtns[static_cast<size_t>(c)];
        btn.setButtonText(NDeEss::params::kChannelModeShortNames[static_cast<size_t>(c)]);
        btn.getProperties().set("accent", c == NDeEss::params::kChStereo ? "eab354" : "4ea8e8");
        btn.getProperties().set("solidOn", true);
        btn.setTooltip("Stereo / Mid / Side / Dual-Mono processing mode");
        btn.onClick = [this, c]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NDeEss::params::channelMode, static_cast<float>(c));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    // ---- Lower Deck: Rotary Knobs ----
    auto setupKnob = [this, &state](juce::Slider& s, const char* paramId,
                                    const juce::String& accentHex, bool bipolar, double defVal)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        s.onValueChange = [this] { repaint(0, 326, getWidth(), getHeight() - 326); };
        addAndMakeVisible(s);
        sliderAttachments.push_back(std::make_unique<SliderAttachment>(state, paramId, s));
    };

    setupKnob(freqSlider,      NDeEss::params::freq,      "eab354", false, 6500.0);
    setupKnob(widthSlider,     NDeEss::params::width,     "eab354", false, 1.6);
    setupKnob(thresholdSlider, NDeEss::params::threshold, "f0a038", false, -20.0);
    setupKnob(rangeSlider,     NDeEss::params::range,     "f0a038", false, 12.0);
    setupKnob(sharpnessSlider, NDeEss::params::sharpness, "4ea8e8", false, 55.0);
    setupKnob(attackSlider,    NDeEss::params::attack,    "4ea8e8", false, 1.5);
    setupKnob(releaseSlider,   NDeEss::params::release,   "4ea8e8", false, 65.0);
    setupKnob(lookaheadSlider, NDeEss::params::lookahead, "4ea8e8", false, 1.5);
    setupKnob(mixSlider,       NDeEss::params::mix,       "42c288", false, 100.0);
    setupKnob(outputSlider,    NDeEss::params::output,    "42c288", true,  0.0);

    // ---- Overlay Preset Browser (added LAST) ----
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nDeEss";
    adapter.filePatterns = "*.xml";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        const int numFactory = static_cast<int>(NDeEss::presets::kFactoryPresets.size());
        for (int i = 0; i < numFactory; ++i)
        {
            const auto& fp = NDeEss::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = fp.name;
            e.category = fp.category;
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
                statusOut = "Loaded user preset: " + entry.name;
                return true;
            }
            statusOut = "Failed to load preset.";
            return false;
        }
        processor.setCurrentProgram(entry.factoryIndex);
        currentUserPresetPath.clear();
        statusOut = "Loaded factory preset: " + entry.name;
        return true;
    };
    adapter.onSaveAs = [this] { savePresetDialog(); };
    adapter.onInit = [this]
    {
        processor.setCurrentProgram(0);
        currentUserPresetPath.clear();
        updatePresetDisplay();
    };
    adapter.importPreset = [this](const juce::File& f, juce::String& statusOut)
    {
        if (processor.loadPresetFromFile(f))
        {
            currentUserPresetPath = f.getFullPathName();
            statusOut = "Imported: " + f.getFileNameWithoutExtension();
            return true;
        }
        statusOut = "Invalid preset XML file.";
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

    const float savedScale = nbundle::loadSavedUiScale("nDeEss", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScaleFactors);
    setSize(kBaseWidth, kBaseHeight);
    applyUiScale(scaleIndex, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NDeEssAudioProcessorEditor::~NDeEssAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NDeEssAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nDeEss")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NDeEssAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, static_cast<int>(kScaleFactors.size()) - 1);
    const float s = kScaleFactors[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    setScaleFactor(s);
    setSize(kBaseWidth, kBaseHeight);
    if (persist)
        nbundle::saveUiScale("nDeEss", s);
}

void NDeEssAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nDeEss Preset", getUserPresetDir().getChildFile("My DeEsser.xml"), "*.xml");

    juce::Component::SafePointer<NDeEssAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto file = fc.getResult();
                                 if (file != juce::File{})
                                 {
                                     if (!file.hasFileExtension(".xml"))
                                         file = file.withFileExtension(".xml");
                                     if (safeThis->processor.savePresetToFile(file))
                                     {
                                         safeThis->currentUserPresetPath = file.getFullPathName();
                                         safeThis->updatePresetDisplay();
                                         if (safeThis->presetBrowser && safeThis->presetBrowser->isVisible())
                                             safeThis->presetBrowser->refresh();
                                     }
                                 }
                             });
}

void NDeEssAudioProcessorEditor::updatePresetDisplay()
{
    if (currentUserPresetPath.isNotEmpty())
    {
        presetDisplay.setContent("USER", processor.getCurrentPresetName(), "User", nbundle::theme::kSky);
        return;
    }

    const int idx = std::clamp(processor.getCurrentProgram(), 0,
                               static_cast<int>(NDeEss::presets::kFactoryPresets.size()) - 1);
    const auto& fp = NDeEss::presets::kFactoryPresets[static_cast<size_t>(idx)];
    presetDisplay.setContent("FACTORY", fp.name, fp.category, nbundle::theme::kGold);
}

void NDeEssAudioProcessorEditor::refreshControlStates()
{
    auto& state = processor.getState();
    const bool bypassed = nbundle::dsp::loadBool(state, NDeEss::params::bypass, false);
    const int mode = std::clamp(nbundle::dsp::loadInt(state, NDeEss::params::mode, 0), 0, NDeEss::params::kModeCount - 1);
    const int chMode = std::clamp(nbundle::dsp::loadInt(state, NDeEss::params::channelMode, 0), 0, NDeEss::params::kChCount - 1);

    powerBtn.setToggleState(!bypassed, juce::dontSendNotification);
    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);

    for (int m = 0; m < NDeEss::params::kModeCount; ++m)
        modeBtns[static_cast<size_t>(m)].setToggleState(m == mode, juce::dontSendNotification);

    for (int c = 0; c < NDeEss::params::kChCount; ++c)
        chModeBtns[static_cast<size_t>(c)].setToggleState(c == chMode, juce::dontSendNotification);

    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NDeEssAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeters();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);

    meterBridge.setLevels(currentMeters.inDbL, currentMeters.inDbR,
                          currentMeters.outDbL, currentMeters.outDbR,
                          currentMeters.currentGrDb, true);

    refreshControlStates();

    // Only repaint lower status footers when their telemetry actually changes (no full-editor 30 Hz repaint)
    auto& state = processor.getState();
    const int mode = std::clamp(nbundle::dsp::loadInt(state, NDeEss::params::mode, 0), 0, NDeEss::params::kModeCount - 1);
    const bool relOn = nbundle::dsp::loadBool(state, NDeEss::params::relative, true);
    const int latSmp = processor.getDsp().getLatencySamples();
    if (mode != lastRenderedMode || relOn != lastRenderedRel)
    {
        lastRenderedMode = mode;
        lastRenderedRel = relOn;
        repaint(detectionCardRect);
        repaint(dynamicsCardRect);
    }
    if (latSmp != lastRenderedLat)
    {
        lastRenderedLat = latSmp;
        repaint(dynamicsCardRect);
    }
    if (std::abs(currentMeters.peakGrDb - lastRenderedPeakGr) >= 0.05f)
    {
        lastRenderedPeakGr = currentMeters.peakGrDb;
        repaint(outputCardRect);
    }
}

void NDeEssAudioProcessorEditor::resized()
{
    // Header (y = 0..48)
    const int hy = 11;
    const int hh = 26;

    powerBtn.setBounds(182, hy, 30, hh);

    prevPresetBtn.setBounds(220, hy, 24, hh);
    presetDisplay.setBounds(247, hy, 230, hh);
    nextPresetBtn.setBounds(480, hy, 24, hh);
    savePresetBtn.setBounds(508, hy, 44, hh);

    slotABtn.setBounds(560, hy, 24, hh);
    copyABBtn.setBounds(586, hy, 20, hh);
    slotBBtn.setBounds(608, hy, 24, hh);

    undoBtn.setBounds(640, hy, 44, hh);
    redoBtn.setBounds(688, hy, 44, hh);

    extScBtn.setBounds(740, hy, 56, hh);
    scListenBtn.setBounds(801, hy, 72, hh);
    deltaBtn.setBounds(878, hy, 54, hh);
    autoBtn.setBounds(937, hy, 50, hh);
    scaleBtn.setBounds(996, hy, 52, hh);

    // Upper Deck (y = 58..318, h = 260)
    oledDisplay->setBounds(12, 58, 936, 260);
    meterBridge.setBounds(958, 58, 90, 260);

    // Lower Deck Cards (y = 328..528, h = 200)
    focusCardRect     = { 12,  328, 310, 200 };
    detectionCardRect = { 332, 328, 276, 200 };
    dynamicsCardRect  = { 618, 328, 266, 200 };
    outputCardRect    = { 894, 328, 154, 200 };

    // Card 1: MODE & FOCUS
    {
        const int bx0 = focusCardRect.getX() + 9;
        const int bw = 46;
        const int bgap = 3;
        for (int m = 0; m < NDeEss::params::kModeCount; ++m)
            modeBtns[static_cast<size_t>(m)].setBounds(bx0 + m * (bw + bgap), focusCardRect.getY() + 28, bw, 22);

        const int ky = focusCardRect.getY() + 74;
        const int ks = 56;
        freqSlider.setBounds(focusCardRect.getX() + 58, ky, ks, ks);
        widthSlider.setBounds(focusCardRect.getX() + 196, ky, ks, ks);

        const int cbx0 = focusCardRect.getX() + 10;
        const int cbw = 69;
        const int cbgap = 5;
        for (int c = 0; c < NDeEss::params::kChCount; ++c)
            chModeBtns[static_cast<size_t>(c)].setBounds(cbx0 + c * (cbw + cbgap), focusCardRect.getBottom() - 30, cbw, 22);
    }

    // Card 2: DETECTION (3 knobs)
    {
        const int ks = 58;
        const int ky = detectionCardRect.getY() + 74;
        const int colW = (detectionCardRect.getWidth() - 18) / 3;
        const int x0 = detectionCardRect.getX() + 9;
        thresholdSlider.setBounds(x0 + colW * 0 + (colW - ks) / 2, ky, ks, ks);
        rangeSlider.setBounds    (x0 + colW * 1 + (colW - ks) / 2, ky, ks, ks);
        sharpnessSlider.setBounds(x0 + colW * 2 + (colW - ks) / 2, ky, ks, ks);
    }

    // Card 3: DYNAMICS (3 knobs)
    {
        const int ks = 58;
        const int ky = dynamicsCardRect.getY() + 74;
        const int colW = (dynamicsCardRect.getWidth() - 18) / 3;
        const int x0 = dynamicsCardRect.getX() + 9;
        attackSlider.setBounds   (x0 + colW * 0 + (colW - ks) / 2, ky, ks, ks);
        releaseSlider.setBounds  (x0 + colW * 1 + (colW - ks) / 2, ky, ks, ks);
        lookaheadSlider.setBounds(x0 + colW * 2 + (colW - ks) / 2, ky, ks, ks);
    }

    // Card 4: OUTPUT (2 knobs)
    {
        const int ks = 56;
        const int ky = outputCardRect.getY() + 75;
        const int colW = (outputCardRect.getWidth() - 14) / 2;
        const int x0 = outputCardRect.getX() + 7;
        mixSlider.setBounds   (x0 + colW * 0 + (colW - ks) / 2, ky, ks, ks);
        outputSlider.setBounds(x0 + colW * 1 + (colW - ks) / 2, ky, ks, ks);
    }

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds());
}

void NDeEssAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;

    g.fillAll(kBgObsidian);

    // Header surface
    g.setColour(kBgHeader);
    g.fillRect(0, 0, getWidth(), 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(getWidth()));

    // Brand badge
    drawBrandBadge(g, { 14, 4, 162, 40 }, "nDeEss", "RESONANCE & DE-ESSER");

    // Lower deck cards
    nbundle::drawCard(g, focusCardRect,     "MODE & FOCUS", kGold);
    nbundle::drawCard(g, detectionCardRect, "DETECTION",    kAmber);
    nbundle::drawCard(g, dynamicsCardRect,  "DYNAMICS",     kSky);
    nbundle::drawCard(g, outputCardRect,    "OUTPUT",       kEmerald);

    auto& state = processor.getState();
    const int mode       = std::clamp(nbundle::dsp::loadInt(state, NDeEss::params::mode, 0), 0, NDeEss::params::kModeCount - 1);
    const float freqHz   = nbundle::dsp::loadFloat(state, NDeEss::params::freq, 6500.0f);
    const float widthQ   = nbundle::dsp::loadFloat(state, NDeEss::params::width, 1.6f);
    const float threshDb = nbundle::dsp::loadFloat(state, NDeEss::params::threshold, -20.0f);
    const float rangeDb  = nbundle::dsp::loadFloat(state, NDeEss::params::range, 12.0f);
    const float sharpPct = nbundle::dsp::loadFloat(state, NDeEss::params::sharpness, 55.0f);
    const float attMs    = nbundle::dsp::loadFloat(state, NDeEss::params::attack, 1.5f);
    const float relMs    = nbundle::dsp::loadFloat(state, NDeEss::params::release, 65.0f);
    const float lookMs   = nbundle::dsp::loadFloat(state, NDeEss::params::lookahead, 1.5f);
    const float mixPct   = nbundle::dsp::loadFloat(state, NDeEss::params::mix, 100.0f);
    const float outDb    = nbundle::dsp::loadFloat(state, NDeEss::params::output, 0.0f);
    const bool relOn     = nbundle::dsp::loadBool(state, NDeEss::params::relative, true);

    // Knob readouts
    nbundle::drawKnobReadout(g, freqSlider,      "FREQUENCY", nbundle::fmtFreq(freqHz));
    nbundle::drawKnobReadout(g, widthSlider,     "WIDTH / Q", "Q " + juce::String(widthQ, 2));

    nbundle::drawKnobReadout(g, thresholdSlider, "THRESH",    nbundle::fmtDb(threshDb, false));
    nbundle::drawKnobReadout(g, rangeSlider,     "MAX RANGE", juce::String(rangeDb, 1) + " dB");
    nbundle::drawKnobReadout(g, sharpnessSlider, "SHARPNESS", nbundle::fmtPct(sharpPct));

    nbundle::drawKnobReadout(g, attackSlider,    "ATTACK",    nbundle::fmtMs(attMs));
    nbundle::drawKnobReadout(g, releaseSlider,   "RELEASE",   nbundle::fmtMs(relMs));
    nbundle::drawKnobReadout(g, lookaheadSlider, "LOOKAHEAD", nbundle::fmtMs(lookMs));

    nbundle::drawKnobReadout(g, mixSlider,       "MIX",       nbundle::fmtPct(mixPct));
    nbundle::drawKnobReadout(g, outputSlider,    "OUTPUT",    nbundle::fmtDb(outDb, true));

    // Bottom status strips inside cards 2, 3, 4
    auto drawCardFoot = [&](const juce::Rectangle<int>& card, const juce::String& text, juce::Colour col)
    {
        const auto strip = juce::Rectangle<float>(static_cast<float>(card.getX() + 10),
                                                  static_cast<float>(card.getBottom() - 28),
                                                  static_cast<float>(card.getWidth() - 20), 19.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(strip, 4.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(strip, 4.0f, 0.8f);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(col);
        g.drawText(text, strip, juce::Justification::centred);
    };

    const juce::String detFoot = (mode == NDeEss::params::kSpectral)
        ? (juce::String("STFT 1024-PT 75% OLA") + (relOn ? "  |  AUTO" : "  |  ABS"))
        : (mode == NDeEss::params::kResonance)
            ? ("16-BAND NORM Q " + juce::String(2.4f + 6.6f * sharpPct * 0.01f, 1) + (relOn ? "  |  AUTO" : "  |  ABS"))
            : (mode == NDeEss::params::kVocal && relOn)
                ? "VOICED / SIBILANCE FORMANT GUARD"
                : (relOn ? "RELATIVE RMS TRACKING" : "ABSOLUTE LEVEL TRACKING");
    drawCardFoot(detectionCardRect, detFoot,
                 (mode == NDeEss::params::kSpectral || mode == NDeEss::params::kResonance || (mode == NDeEss::params::kVocal && relOn)) ? kSky : kTextMuted);

    const int latSmp = processor.getDsp().getLatencySamples();
    const double latMs = (static_cast<double>(latSmp) * 1000.0) / std::max(8000.0, processor.getActiveSampleRate());
    drawCardFoot(dynamicsCardRect,
                 "LATENCY: " + juce::String(latMs, 2) + " ms (" + juce::String(latSmp) + " smp)",
                 mode == NDeEss::params::kSpectral ? kSky : kTextMuted);

    drawCardFoot(outputCardRect,
                 "PEAK GR -" + juce::String(currentMeters.peakGrDb, 1) + " dB",
                 currentMeters.peakGrDb > 0.3f ? kAmber : kTextMuted);
}

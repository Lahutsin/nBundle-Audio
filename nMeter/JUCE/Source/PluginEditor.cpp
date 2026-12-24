#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1140;
constexpr int kBaseHeight = 620;
constexpr std::array<float, 4> kUiScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

struct DeliveryTargetPreset
{
    const char* label;
    const char* tooltip;
    float lufs;
    int tpCeilingIdx; // 0 = -1.0, 1 = -2.0, 2 = -0.3
};

constexpr std::array<DeliveryTargetPreset, 5> kDeliveryPresets {{
    { "SPOTIFY", "Spotify / Streaming: -14.0 LUFS / -1.0 dBTP", -14.0f, 0 },
    { "APPLE",   "Apple Music: -16.0 LUFS / -1.0 dBTP",         -16.0f, 0 },
    { "R128",    "EBU R128 Broadcast: -23.0 LUFS / -1.0 dBTP",  -23.0f, 0 },
    { "CLUB",    "Club / EDM Master: -8.0 LUFS / -0.3 dBTP",     -8.0f, 2 },
    { "CUSTOM",  "Custom Loudness & True Peak Ceiling",          -14.0f, 0 }
}};

void setParamPlain(juce::AudioProcessorValueTreeState& state, const char* id, float plainVal)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(plainVal));
}

float getParamPlain(juce::AudioProcessorValueTreeState& state, const char* id, float defVal = 0.0f)
{
    if (auto* v = state.getRawParameterValue(id))
        return v->load(std::memory_order_relaxed);
    return defVal;
}

float slopeIndexToDbPerOct(int idx) noexcept
{
    if (idx == 0) return 0.0f;
    if (idx == 1) return 3.0f;
    return 4.5f;
}

juce::String fmtLufs(float v)
{
    if (v <= -69.5f) return "-inf";
    return juce::String(v, 1);
}

juce::String fmtDbTile(float v)
{
    if (v <= -59.5f) return "-inf";
    return juce::String(v, 1);
}
} // namespace

// ============================================================================
// Recessed OLED Spectrum Analyzer (4096-pt + M/S) & Loudness/TP History Display
// ============================================================================
SpectrumOledDisplay::SpectrumOledDisplay(NMeterAudioProcessor& proc) : processor(proc)
{
    visual.liveDb.fill(-96.0f);
    visual.peakHoldDb.fill(-96.0f);
    visual.sideDb.fill(-96.0f);
    visual.refDb.fill(-96.0f);
}

void SpectrumOledDisplay::updateData(const NMeter::VisualSnapshot& vis, const NMeter::MeterSnapshot& meters)
{
    visual = vis;
    latestMeters = meters;
    repaint();
}

float SpectrumOledDisplay::getTargetCenterDb(float freqHz, int targetIdx, float slopeDbPerOct) const noexcept
{
    const float logF = std::log2(std::max(20.0f, freqHz) / 1000.0f);
    float base45 = -24.0f;

    const float subRolloff = (freqHz < 42.0f) ? (-6.0f * std::log2(42.0f / std::max(20.0f, freqHz))) : 0.0f;
    const float airRolloff = (freqHz > 11000.0f) ? (-7.0f * std::log2(freqHz / 11000.0f)) : 0.0f;

    switch (targetIdx)
    {
        case 0: // MODERN (balanced punchy pop/electronic)
            base45 = -36.5f
                     + 2.4f * std::exp(-std::pow((logF + 3.6f) / 1.1f, 2.0f))
                     - 1.0f * std::exp(-std::pow((logF + 1.2f) / 1.0f, 2.0f))
                     + 1.6f * std::exp(-std::pow((logF - 1.6f) / 1.3f, 2.0f));
            break;
        case 1: // MASTER (flat transparent mastering curve)
            base45 = -37.5f
                     + 0.8f * std::exp(-std::pow((logF + 3.4f) / 1.3f, 2.0f))
                     - 0.3f * logF;
            break;
        case 2: // CLUB (extended sub & bright top)
            base45 = -36.0f
                     + 4.5f * std::exp(-std::pow((logF + 4.1f) / 1.1f, 2.0f))
                     - 1.6f * std::exp(-std::pow((logF + 1.0f) / 1.1f, 2.0f))
                     + 2.4f * std::exp(-std::pow((logF - 2.4f) / 1.4f, 2.0f));
            break;
        case 3: // WARM (analog / vinyl tilt)
            base45 = -37.0f
                     + 2.0f * std::exp(-std::pow((logF + 3.0f) / 1.4f, 2.0f))
                     - 1.2f * std::max(0.0f, logF);
            break;
        default:
            break;
    }

    const float slopeAdjust = (slopeDbPerOct - 4.5f) * logF;
    return base45 + subRolloff + airRolloff + slopeAdjust;
}

void SpectrumOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED well
    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.18f), bounds.getX(), bounds.getY(),
                                           kSurfaceWell.brighter(0.04f), bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle(bounds, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);

    const int mode = juce::jlimit(0, NMeter::params::kDisplayModeCount - 1,
                                  static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::displayMode, 0.0f))));
    if (mode == 1)
        paintHistoryMode(g, bounds);
    else
        paintSpectrumMode(g, bounds);
}

void SpectrumOledDisplay::paintSpectrumMode(juce::Graphics& g, const juce::Rectangle<float>& bounds)
{
    using namespace nbundle::theme;

    const int targetIdx = juce::jlimit(0, NMeter::params::kTonalTargetCount - 1,
                                       static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::tonalTarget, 0.0f))));
    const int slopeIdx = juce::jlimit(0, NMeter::params::kSlopeCount - 1,
                                      static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::fftSlope, 2.0f))));
    const bool peakHoldOn = getParamPlain(processor.getState(), NMeter::params::peakHold, 1.0f) > 0.5f;
    const bool showRefSpec = getParamPlain(processor.getState(), NMeter::params::showRefSpec, 1.0f) > 0.5f;
    const bool showMsSpec = getParamPlain(processor.getState(), NMeter::params::showMsSpec, 0.0f) > 0.5f;
    const float slopeDbPerOct = slopeIndexToDbPerOct(slopeIdx);

    const auto plot = bounds.reduced(36.0f, 26.0f).withTrimmedBottom(4.0f).withTrimmedRight(-18.0f);

    constexpr float minHz = 20.0f;
    constexpr float maxHz = 20000.0f;
    constexpr float minDb = -66.0f;
    constexpr float maxDb = 0.0f;

    auto freqToX = [&](float hz) -> float {
        const float norm = std::log(std::clamp(hz, minHz, maxHz) / minHz) / std::log(maxHz / minHz);
        return plot.getX() + norm * plot.getWidth();
    };
    auto dbToY = [&](float db) -> float {
        const float norm = std::clamp((db - minDb) / (maxDb - minDb), 0.0f, 1.0f);
        return plot.getBottom() - norm * plot.getHeight();
    };

    // Grid lines: Horizontal dB
    g.setFont(juce::Font(juce::FontOptions(8.5f)));
    const std::array<float, 6> gridDbs { 0.0f, -12.0f, -24.0f, -36.0f, -48.0f, -60.0f };
    for (float db : gridDbs)
    {
        const float y = dbToY(db);
        g.setColour(kCardBorder.withAlpha(db == 0.0f ? 0.65f : 0.35f));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
        g.setColour(kTextDim);
        g.drawText(juce::String(static_cast<int>(db)),
                   static_cast<int>(bounds.getX()) + 4, juce::roundToInt(y) - 6, 28, 12,
                   juce::Justification::centredRight);
    }

    // Grid lines: Vertical frequencies
    const std::array<float, 10> gridHz { 30.0f, 60.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
    const std::array<const char*, 10> gridLbl { "30", "60", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
    for (size_t i = 0; i < gridHz.size(); ++i)
    {
        const float x = freqToX(gridHz[i]);
        g.setColour(kCardBorder.withAlpha(0.32f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        g.setColour(kTextDim);
        g.drawText(gridLbl[i], juce::roundToInt(x) - 14, static_cast<int>(plot.getBottom()) + 4, 28, 12,
                   juce::Justification::centred);
    }

    // Tonal Balance Zone Dividers & Labels
    if (targetIdx < 4)
    {
        const float x250 = freqToX(250.0f);
        const float x2k  = freqToX(2000.0f);
        const float x6k  = freqToX(6000.0f);

        g.setColour(kEmerald.withAlpha(0.16f));
        g.drawVerticalLine(juce::roundToInt(x250), plot.getY(), plot.getBottom());
        g.drawVerticalLine(juce::roundToInt(x2k),  plot.getY(), plot.getBottom());
        g.drawVerticalLine(juce::roundToInt(x6k),  plot.getY(), plot.getBottom());

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kEmerald.withAlpha(0.55f));
        g.drawText("LOW",      static_cast<int>(plot.getX()), static_cast<int>(plot.getY()) + 2, static_cast<int>(x250 - plot.getX()), 12, juce::Justification::centred);
        g.drawText("LOW-MID",  static_cast<int>(x250),        static_cast<int>(plot.getY()) + 2, static_cast<int>(x2k - x250),         12, juce::Justification::centred);
        g.drawText("HIGH-MID", static_cast<int>(x2k),         static_cast<int>(plot.getY()) + 2, static_cast<int>(x6k - x2k),          12, juce::Justification::centred);
        g.drawText("HIGH",     static_cast<int>(x6k),         static_cast<int>(plot.getY()) + 2, static_cast<int>(plot.getRight() - x6k), 12, juce::Justification::centred);

        constexpr int kTargetPts = 120;
        juce::Path targetBand, targetCenter;
        for (int i = 0; i < kTargetPts; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(kTargetPts - 1);
            const float hz = minHz * std::pow(maxHz / minHz, norm);
            const float x = plot.getX() + norm * plot.getWidth();
            const float cDb = getTargetCenterDb(hz, targetIdx, slopeDbPerOct);
            const float yHi = dbToY(cDb + 3.4f);
            const float yC  = dbToY(cDb);
            if (i == 0)
            {
                targetBand.startNewSubPath(x, yHi);
                targetCenter.startNewSubPath(x, yC);
            }
            else
            {
                targetBand.lineTo(x, yHi);
                targetCenter.lineTo(x, yC);
            }
        }
        for (int i = kTargetPts - 1; i >= 0; --i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(kTargetPts - 1);
            const float hz = minHz * std::pow(maxHz / minHz, norm);
            const float x = plot.getX() + norm * plot.getWidth();
            const float cDb = getTargetCenterDb(hz, targetIdx, slopeDbPerOct);
            targetBand.lineTo(x, dbToY(cDb - 3.4f));
        }
        targetBand.closeSubPath();

        g.saveState();
        g.reduceClipRegion(plot.toNearestInt());
        g.setColour(kEmerald.withAlpha(0.11f));
        g.fillPath(targetBand);
        g.setColour(kEmerald.withAlpha(0.32f));
        g.strokePath(targetBand, juce::PathStrokeType(1.0f));

        juce::Path dashedCenter;
        const float dashLens[2] = { 4.0f, 4.0f };
        juce::PathStrokeType(1.0f).createDashedStroke(dashedCenter, targetCenter, dashLens, 2);
        g.setColour(kEmerald.withAlpha(0.45f));
        g.fillPath(dashedCenter);
        g.restoreState();
    }

    // Helper to sample smoothed 4096-pt spectrum magnitude at frequency hz with ~1/12 octave averaging
    const double sr = std::max(8000.0, visual.sampleRate);
    const double binHz = sr / static_cast<double>(NMeter::kFftSize);
    auto sampleSpectrumDb = [&](const std::array<float, NMeter::kSpectrumBins>& arr, float hz) -> float {
        const float fLo = hz * 0.94f;
        const float fHi = hz * 1.06f;
        const int bLo = std::clamp(static_cast<int>(std::floor(fLo / binHz)), 1, NMeter::kSpectrumBins - 1);
        const int bHi = std::clamp(static_cast<int>(std::ceil(fHi / binHz)), bLo, NMeter::kSpectrumBins - 1);
        if (bLo == bHi)
        {
            const float exactBin = static_cast<float>(hz / binHz);
            const int b0 = std::clamp(static_cast<int>(std::floor(exactBin)), 1, NMeter::kSpectrumBins - 2);
            const float frac = std::clamp(exactBin - static_cast<float>(b0), 0.0f, 1.0f);
            return arr[static_cast<size_t>(b0)] * (1.0f - frac) + arr[static_cast<size_t>(b0 + 1)] * frac;
        }
        float sum = 0.0f;
        for (int b = bLo; b <= bHi; ++b)
            sum += arr[static_cast<size_t>(b)];
        return sum / static_cast<float>(bHi - bLo + 1);
    };

    constexpr int kCurvePts = 240;
    g.saveState();
    g.reduceClipRegion(plot.toNearestInt());

    // Reference Track Spectrum Overlay (Sapphire Blue)
    if (visual.hasRefSpectrum && showRefSpec)
    {
        juce::Path refFill, refLine;
        refFill.startNewSubPath(plot.getX(), plot.getBottom());
        for (int i = 0; i < kCurvePts; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const float hz = minHz * std::pow(maxHz / minHz, norm);
            const float x = plot.getX() + norm * plot.getWidth();
            const float y = dbToY(sampleSpectrumDb(visual.refDb, hz));
            refFill.lineTo(x, y);
            if (i == 0) refLine.startNewSubPath(x, y);
            else        refLine.lineTo(x, y);
        }
        refFill.lineTo(plot.getRight(), plot.getBottom());
        refFill.closeSubPath();

        g.setGradientFill(juce::ColourGradient(kSky.withAlpha(0.24f), 0.0f, plot.getY(),
                                               kSky.withAlpha(0.02f), 0.0f, plot.getBottom(), false));
        g.fillPath(refFill);
        g.setColour(kSky.withAlpha(0.92f));
        g.strokePath(refLine, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Live Mix / Mid Spectrum (Champagne Gold) + Peak Hold
    juce::Path liveFill, liveLine, peakLine;
    liveFill.startNewSubPath(plot.getX(), plot.getBottom());
    for (int i = 0; i < kCurvePts; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
        const float hz = minHz * std::pow(maxHz / minHz, norm);
        const float x = plot.getX() + norm * plot.getWidth();
        const float yLive = dbToY(sampleSpectrumDb(visual.liveDb, hz));
        const float yPeak = dbToY(sampleSpectrumDb(visual.peakHoldDb, hz));

        liveFill.lineTo(x, yLive);
        if (i == 0)
        {
            liveLine.startNewSubPath(x, yLive);
            peakLine.startNewSubPath(x, yPeak);
        }
        else
        {
            liveLine.lineTo(x, yLive);
            peakLine.lineTo(x, yPeak);
        }
    }
    liveFill.lineTo(plot.getRight(), plot.getBottom());
    liveFill.closeSubPath();

    const juce::Colour mainCol = latestMeters.monitoringRef ? kSky : kGold;
    g.setGradientFill(juce::ColourGradient(mainCol.withAlpha(0.32f), 0.0f, plot.getY(),
                                           mainCol.withAlpha(0.02f), 0.0f, plot.getBottom(), false));
    g.fillPath(liveFill);

    if (peakHoldOn)
    {
        g.setColour(mainCol.brighter(0.25f).withAlpha(0.50f));
        g.strokePath(peakLine, juce::PathStrokeType(1.0f));
    }

    g.setColour(mainCol);
    g.strokePath(liveLine, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Side Spectrum Overlay (Orchid-Violet) when M/S toggle is ON
    if (showMsSpec && visual.hasSideSpectrum)
    {
        juce::Path sideFill, sideLine;
        sideFill.startNewSubPath(plot.getX(), plot.getBottom());
        for (int i = 0; i < kCurvePts; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const float hz = minHz * std::pow(maxHz / minHz, norm);
            const float x = plot.getX() + norm * plot.getWidth();
            const float ySide = dbToY(sampleSpectrumDb(visual.sideDb, hz));
            sideFill.lineTo(x, ySide);
            if (i == 0) sideLine.startNewSubPath(x, ySide);
            else        sideLine.lineTo(x, ySide);
        }
        sideFill.lineTo(plot.getRight(), plot.getBottom());
        sideFill.closeSubPath();

        g.setGradientFill(juce::ColourGradient(kModAccent.withAlpha(0.24f), 0.0f, plot.getY(),
                                               kModAccent.withAlpha(0.02f), 0.0f, plot.getBottom(), false));
        g.fillPath(sideFill);
        g.setColour(kModAccent.withAlpha(0.95f));
        g.strokePath(sideLine, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.restoreState();

    // Header bar inside OLED
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("4096-PT FFT SPECTRUM & TONAL BALANCE", static_cast<int>(bounds.getX()) + 12,
               static_cast<int>(bounds.getY()) + 6, 260, 14, juce::Justification::centredLeft);

    // Legend pills on top-right
    float rx = bounds.getRight() - 10.0f;
    auto drawPill = [&](const juce::String& txt, juce::Colour col) {
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), txt) + 14;
        rx -= static_cast<float>(w);
        const juce::Rectangle<float> pr(rx, bounds.getY() + 5.0f, static_cast<float>(w), 15.0f);
        g.setColour(col.withAlpha(0.14f));
        g.fillRoundedRectangle(pr, 3.5f);
        g.setColour(col.withAlpha(0.55f));
        g.drawRoundedRectangle(pr, 3.5f, 0.8f);
        g.setColour(col.brighter(0.2f));
        g.drawText(txt, pr, juce::Justification::centred);
        rx -= 6.0f;
    };

    drawPill(NMeter::params::kSlopeNames[static_cast<size_t>(slopeIdx)], kTextMuted);
    if (targetIdx < 4)
        drawPill(juce::String("TARGET: ") + NMeter::params::kTonalTargetNames[static_cast<size_t>(targetIdx)], kEmerald);
    if (visual.hasRefSpectrum && showRefSpec)
        drawPill("REF", kSky);
    if (showMsSpec)
        drawPill("SIDE", kModAccent);
    drawPill(showMsSpec ? "MID" : (latestMeters.monitoringRef ? "MONITOR: REF" : "LIVE MIX"),
             latestMeters.monitoringRef ? kSky : kGold);
}

void SpectrumOledDisplay::paintHistoryMode(juce::Graphics& g, const juce::Rectangle<float>& bounds)
{
    using namespace nbundle::theme;

    const float targetLufs = getParamPlain(processor.getState(), NMeter::params::targetLufs, -14.0f);
    const int tpCeilIdx = juce::jlimit(0, NMeter::params::kTpCeilingCount - 1,
                                       static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::tpCeiling, 0.0f))));
    const float tpCeilDb = NMeter::params::kTpCeilingValues[static_cast<size_t>(tpCeilIdx)];

    const auto plot = bounds.reduced(36.0f, 26.0f).withTrimmedBottom(4.0f).withTrimmedRight(-18.0f);

    constexpr float minDb = -48.0f;
    constexpr float maxDb = 2.0f;

    auto dbToY = [&](float db) -> float {
        const float norm = std::clamp((db - minDb) / (maxDb - minDb), 0.0f, 1.0f);
        return plot.getBottom() - norm * plot.getHeight();
    };

    // Horizontal LUFS / dBTP grid lines
    g.setFont(juce::Font(juce::FontOptions(8.5f)));
    const std::array<float, 8> gridDbs { 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -30.0f, -36.0f, -42.0f };
    for (float db : gridDbs)
    {
        const float y = dbToY(db);
        g.setColour(kCardBorder.withAlpha(db == 0.0f ? 0.65f : 0.35f));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
        g.setColour(kTextDim);
        g.drawText(juce::String(static_cast<int>(db)),
                   static_cast<int>(bounds.getX()) + 4, juce::roundToInt(y) - 6, 28, 12,
                   juce::Justification::centredRight);
    }

    // Vertical time grid lines (-30s .. NOW)
    const std::array<const char*, 7> timeLbls { "-30s", "-25s", "-20s", "-15s", "-10s", "-5s", "NOW" };
    for (size_t i = 0; i < timeLbls.size(); ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(timeLbls.size() - 1);
        const float x = plot.getX() + norm * plot.getWidth();
        g.setColour(kCardBorder.withAlpha(0.32f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        g.setColour(kTextDim);
        g.drawText(timeLbls[i], juce::roundToInt(x) - 16, static_cast<int>(plot.getBottom()) + 4, 32, 12,
                   juce::Justification::centred);
    }

    g.saveState();
    g.reduceClipRegion(plot.toNearestInt());

    // Target LUFS dashed reference line (Emerald)
    {
        const float yT = dbToY(targetLufs);
        juce::Path targetLine, dashed;
        targetLine.startNewSubPath(plot.getX(), yT);
        targetLine.lineTo(plot.getRight(), yT);
        const float dashLens[2] = { 5.0f, 4.0f };
        juce::PathStrokeType(1.2f).createDashedStroke(dashed, targetLine, dashLens, 2);
        g.setColour(kEmerald.withAlpha(0.75f));
        g.fillPath(dashed);
    }

    // True Peak Ceiling dashed reference line (Red Alert)
    {
        const float yC = dbToY(tpCeilDb);
        juce::Path ceilLine, dashed;
        ceilLine.startNewSubPath(plot.getX(), yC);
        ceilLine.lineTo(plot.getRight(), yC);
        const float dashLens[2] = { 3.0f, 3.0f };
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, ceilLine, dashLens, 2);
        g.setColour(kRedAlert.withAlpha(0.65f));
        g.fillPath(dashed);
    }

    const int n = std::clamp(visual.historyCount, 0, NMeter::kHistoryPoints);
    if (n >= 2)
    {
        juce::Path momFill, momLine, stLine, tpLine;
        const int offsetSlots = NMeter::kHistoryPoints - n;
        const float dx = plot.getWidth() / static_cast<float>(NMeter::kHistoryPoints - 1);

        const float xFirst = plot.getX() + static_cast<float>(offsetSlots) * dx;
        momFill.startNewSubPath(xFirst, plot.getBottom());

        for (int i = 0; i < n; ++i)
        {
            const auto& hp = visual.history[static_cast<size_t>(i)];
            const float x = plot.getX() + static_cast<float>(offsetSlots + i) * dx;
            const float yMom = dbToY(hp.momentaryLufs);
            const float ySt  = dbToY(hp.shortTermLufs);
            const float yTp  = dbToY(hp.truePeakDb);

            momFill.lineTo(x, yMom);
            if (i == 0)
            {
                momLine.startNewSubPath(x, yMom);
                stLine.startNewSubPath(x, ySt);
                tpLine.startNewSubPath(x, yTp);
            }
            else
            {
                momLine.lineTo(x, yMom);
                stLine.lineTo(x, ySt);
                tpLine.lineTo(x, yTp);
            }
        }
        const float xLast = plot.getX() + static_cast<float>(offsetSlots + n - 1) * dx;
        momFill.lineTo(xLast, plot.getBottom());
        momFill.closeSubPath();

        // Momentary LUFS fill + soft trace
        g.setGradientFill(juce::ColourGradient(kGold.withAlpha(0.24f), 0.0f, plot.getY(),
                                               kGold.withAlpha(0.02f), 0.0f, plot.getBottom(), false));
        g.fillPath(momFill);
        g.setColour(kAmber.withAlpha(0.50f));
        g.strokePath(momLine, juce::PathStrokeType(1.1f));

        // Short-Term LUFS bold Champagne Gold curve
        g.setColour(kGold);
        g.strokePath(stLine, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // True Peak crisp Cyan trace + Red over-ceiling markers
        g.setColour(kCyan.withAlpha(0.88f));
        g.strokePath(tpLine, juce::PathStrokeType(1.3f));

        g.setColour(kRedAlert);
        for (int i = 0; i < n; ++i)
        {
            const auto& hp = visual.history[static_cast<size_t>(i)];
            if (hp.truePeakDb > tpCeilDb)
            {
                const float x = plot.getX() + static_cast<float>(offsetSlots + i) * dx;
                const float yTp = dbToY(hp.truePeakDb);
                g.fillEllipse(x - 2.2f, yTp - 2.2f, 4.4f, 4.4f);
            }
        }
    }

    g.restoreState();

    // Header bar inside OLED
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("LOUDNESS & TRUE PEAK HISTORY (30s TIMELINE)", static_cast<int>(bounds.getX()) + 12,
               static_cast<int>(bounds.getY()) + 6, 280, 14, juce::Justification::centredLeft);

    float rx = bounds.getRight() - 10.0f;
    auto drawPill = [&](const juce::String& txt, juce::Colour col) {
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), txt) + 14;
        rx -= static_cast<float>(w);
        const juce::Rectangle<float> pr(rx, bounds.getY() + 5.0f, static_cast<float>(w), 15.0f);
        g.setColour(col.withAlpha(0.14f));
        g.fillRoundedRectangle(pr, 3.5f);
        g.setColour(col.withAlpha(0.55f));
        g.drawRoundedRectangle(pr, 3.5f, 0.8f);
        g.setColour(col.brighter(0.2f));
        g.drawText(txt, pr, juce::Justification::centred);
        rx -= 6.0f;
    };

    drawPill("CEIL " + juce::String(tpCeilDb, 1), kRedAlert);
    drawPill("TARGET " + juce::String(targetLufs, 1), kEmerald);
    drawPill("TRUE PEAK", kCyan);
    drawPill("MOM", kAmber);
    drawPill("SHORT-TERM", kGold);
}

// ============================================================================
// Recessed OLED Stereo Goniometer (Vectorscope) & Phase Correlation Meter
// ============================================================================
GoniometerOledDisplay::GoniometerOledDisplay(NMeterAudioProcessor& proc) : processor(proc)
{
    visual.scopeL.fill(0.0f);
    visual.scopeR.fill(0.0f);
}

void GoniometerOledDisplay::updateData(const NMeter::VisualSnapshot& vis, const NMeter::MeterSnapshot& meters)
{
    visual = vis;
    latestMeters = meters;
    repaint();
}

void GoniometerOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED well
    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.18f), bounds.getX(), bounds.getY(),
                                           kSurfaceWell.brighter(0.04f), bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle(bounds, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);

    // Header
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("GONIOMETER / VECTORSCOPE", static_cast<int>(bounds.getX()) + 10,
               static_cast<int>(bounds.getY()) + 6, static_cast<int>(bounds.getWidth()) - 20, 14,
               juce::Justification::centredLeft);

    // Scope circle region
    const auto scopeArea = bounds.withTrimmedTop(24.0f).withTrimmedBottom(98.0f).reduced(12.0f, 4.0f);
    const float radius = std::min(scopeArea.getWidth(), scopeArea.getHeight()) * 0.48f;
    const auto centre = scopeArea.getCentre();

    // Concentric rings
    g.setColour(kCardBorder.withAlpha(0.55f));
    g.drawEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.0f);
    g.setColour(kCardBorder.withAlpha(0.28f));
    g.drawEllipse(centre.x - radius * 0.5f, centre.y - radius * 0.5f, radius, radius, 1.0f);

    // M / S crosshairs
    g.setColour(kCardBorder.withAlpha(0.45f));
    g.drawLine(centre.x, centre.y - radius, centre.x, centre.y + radius, 1.0f);
    g.drawLine(centre.x - radius, centre.y, centre.x + radius, centre.y, 1.0f);

    // L / R 45-degree axes
    const float diag = radius * 0.70710678f;
    g.setColour(kCardBorder.withAlpha(0.30f));
    g.drawLine(centre.x - diag, centre.y - diag, centre.x + diag, centre.y + diag, 1.0f);
    g.drawLine(centre.x + diag, centre.y - diag, centre.x - diag, centre.y + diag, 1.0f);

    // Axis labels
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("M", juce::roundToInt(centre.x) - 8, juce::roundToInt(centre.y - radius) - 13, 16, 12, juce::Justification::centred);
    g.drawText("S", juce::roundToInt(centre.x + radius) + 3, juce::roundToInt(centre.y) - 6, 12, 12, juce::Justification::centred);
    g.drawText("L", juce::roundToInt(centre.x - diag) - 13, juce::roundToInt(centre.y - diag) - 11, 14, 12, juce::Justification::centred);
    g.drawText("R", juce::roundToInt(centre.x + diag) - 1,  juce::roundToInt(centre.y - diag) - 11, 14, 12, juce::Justification::centred);

    // Lissajous stereo trace (rotated 45 deg: M = vertical, S = horizontal)
    const juce::Colour traceCol = latestMeters.monitoringRef ? kSky : kGold;
    juce::Path trail;
    bool started = false;
    constexpr float kInvSqrt2 = 0.70710678f;

    g.saveState();
    juce::Path clipCircle;
    clipCircle.addEllipse(centre.x - radius + 1.0f, centre.y - radius + 1.0f, (radius - 1.0f) * 2.0f, (radius - 1.0f) * 2.0f);
    g.reduceClipRegion(clipCircle);

    for (int i = 0; i < NMeter::kScopePoints; ++i)
    {
        const float l = visual.scopeL[static_cast<size_t>(i)];
        const float r = visual.scopeR[static_cast<size_t>(i)];
        const float sx = std::tanh((r - l) * kInvSqrt2 * 1.45f);
        const float sy = std::tanh((l + r) * kInvSqrt2 * 1.45f);
        const float px = centre.x + sx * radius * 0.94f;
        const float py = centre.y - sy * radius * 0.94f;

        if (!started)
        {
            trail.startNewSubPath(px, py);
            started = true;
        }
        else
        {
            trail.lineTo(px, py);
        }

        if ((i & 1) == 0)
        {
            const float age = static_cast<float>(i) / static_cast<float>(NMeter::kScopePoints);
            g.setColour(traceCol.withAlpha(0.18f + 0.65f * age));
            g.fillEllipse(px - 1.1f, py - 1.1f, 2.2f, 2.2f);
        }
    }

    g.setColour(traceCol.withAlpha(0.32f));
    g.strokePath(trail, juce::PathStrokeType(1.1f));
    g.restoreState();

    // Horizontal divider before Correlation meter
    const float divY = bounds.getBottom() - 92.0f;
    g.setColour(kCardBorder.withAlpha(0.7f));
    g.drawHorizontalLine(juce::roundToInt(divY), bounds.getX() + 10.0f, bounds.getRight() - 10.0f);

    // Phase Correlation Meter (-1 .. +1)
    const float corr = std::clamp(latestMeters.correlation, -1.0f, 1.0f);
    juce::Colour corrCol = kEmerald;
    if (corr < 0.0f) corrCol = kRedAlert;
    else if (corr < 0.30f) corrCol = kGold;

    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("PHASE CORRELATION", static_cast<int>(bounds.getX()) + 12, static_cast<int>(divY) + 7, 140, 13,
               juce::Justification::centredLeft);

    const juce::String corrStr = (corr >= 0.0f ? "+" : "") + juce::String(corr, 2);
    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    g.setColour(corrCol);
    g.drawText(corrStr, static_cast<int>(bounds.getRight()) - 64, static_cast<int>(divY) + 6, 52, 15,
               juce::Justification::centredRight);

    const juce::Rectangle<float> barRect(bounds.getX() + 12.0f, divY + 26.0f, bounds.getWidth() - 24.0f, 12.0f);
    g.setColour(kCtrlBg);
    g.fillRoundedRectangle(barRect, 3.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(barRect, 3.0f, 1.0f);

    const float midX = barRect.getCentreX();
    const float fillX = midX + corr * (barRect.getWidth() * 0.5f - 2.0f);
    const float x0 = std::min(midX, fillX);
    const float x1 = std::max(midX, fillX);
    g.setColour(corrCol);
    g.fillRoundedRectangle(x0, barRect.getY() + 2.0f, std::max(2.0f, x1 - x0), barRect.getHeight() - 4.0f, 2.0f);

    g.setColour(kTextMain.withAlpha(0.75f));
    g.drawVerticalLine(juce::roundToInt(midX), barRect.getY() - 1.0f, barRect.getBottom() + 1.0f);

    g.setFont(juce::Font(juce::FontOptions(8.0f)));
    g.setColour(kTextDim);
    g.drawText("-1", static_cast<int>(barRect.getX()), static_cast<int>(barRect.getBottom()) + 2, 20, 10, juce::Justification::centredLeft);
    g.drawText("0",  juce::roundToInt(midX) - 10,      static_cast<int>(barRect.getBottom()) + 2, 20, 10, juce::Justification::centred);
    g.drawText("+1", static_cast<int>(barRect.getRight()) - 20, static_cast<int>(barRect.getBottom()) + 2, 20, 10, juce::Justification::centredRight);

    // Stereo Width & L/R Balance telemetry row
    const float subY = barRect.getBottom() + 18.0f;
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    const int widthPct = static_cast<int>(std::round(latestMeters.stereoWidth * 100.0f));
    const int balPct   = static_cast<int>(std::round(latestMeters.balance * 100.0f));
    const juce::String balTxt = (std::abs(balPct) <= 1) ? "C" : (balPct < 0 ? ("L" + juce::String(-balPct)) : ("R" + juce::String(balPct)));

    g.drawText("WIDTH: " + juce::String(widthPct) + "%", static_cast<int>(bounds.getX()) + 12, static_cast<int>(subY), 110, 14,
               juce::Justification::centredLeft);
    g.drawText("BAL: " + balTxt, static_cast<int>(bounds.getRight()) - 110, static_cast<int>(subY), 98, 14,
               juce::Justification::centredRight);
}

// ============================================================================
// Main Plugin Editor
// ============================================================================
NMeterAudioProcessorEditor::NMeterAudioProcessorEditor(NMeterAudioProcessor& p)
    : AudioProcessorEditor(&p)
    , processor(p)
    , spectrumDisplay(p)
    , goniometerDisplay(p)
{
    setLookAndFeel(&lnf);

    // Header
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "eab354");
    addAndMakeVisible(powerBtn);
    powerAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NMeter::params::power, powerBtn);

    prevPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() - 1 + n) % n);
            syncPresetUi();
        }
    };
    nextPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() + 1) % n);
            syncPresetUi();
        }
    };
    savePresetBtn.onClick = [this] { promptSaveUserPreset(); };

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
        {
            presetBrowser->refresh();
            presetBrowser->setVisible(true);
            presetBrowser->toFront(true);
        }
    };

    slotABtn.setClickingTogglesState(false);
    slotBBtn.setClickingTogglesState(false);
    slotABtn.getProperties().set("solidOn", true);
    slotBBtn.getProperties().set("solidOn", true);
    slotABtn.onClick = [this] { processor.selectSlot(false); syncDynamicControls(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true);  syncDynamicControls(); };
    copyAbBtn.onClick = [this] { processor.copyActiveToInactive(); };
    copyAbBtn.setTooltip("Copy active A/B state to inactive slot");

    resetBtn.getProperties().set("accent", "e87b4a");
    resetBtn.setTooltip("Reset Integrated LUFS, LRA, Peak Hold, Max True Peak, Over Counter & History");
    resetBtn.onClick = [this]
    {
        processor.getDspMutable().resetMeters();
        refreshVisualsNow();
    };

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % static_cast<int>(kUiScales.size()), true); };

    addAndMakeVisible(prevPresetBtn);
    addAndMakeVisible(presetDisplay);
    addAndMakeVisible(nextPresetBtn);
    addAndMakeVisible(savePresetBtn);
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyAbBtn);
    addAndMakeVisible(slotBBtn);
    addAndMakeVisible(resetBtn);
    addAndMakeVisible(scaleBtn);

    // Upper deck
    addAndMakeVisible(spectrumDisplay);
    addAndMakeVisible(goniometerDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: One-click Delivery Target Presets + Target LUFS knob + TP Ceiling cycle button
    for (int i = 0; i < static_cast<int>(kDeliveryPresets.size()); ++i)
    {
        auto& btn = deliveryPresetBtns[static_cast<size_t>(i)];
        btn.setButtonText(kDeliveryPresets[static_cast<size_t>(i)].label);
        btn.setTooltip(kDeliveryPresets[static_cast<size_t>(i)].tooltip);
        btn.getProperties().set("accent", "eab354");
        btn.onClick = [this, i]
        {
            if (i < 4)
            {
                setParamPlain(processor.getState(), NMeter::params::targetLufs, kDeliveryPresets[static_cast<size_t>(i)].lufs);
                setParamPlain(processor.getState(), NMeter::params::tpCeiling, static_cast<float>(kDeliveryPresets[static_cast<size_t>(i)].tpCeilingIdx));
                syncDynamicControls();
                repaint();
            }
        };
        addAndMakeVisible(btn);
    }

    nbundle::configureRotary(targetLufsKnob, "eab354", false, -14.0);
    addAndMakeVisible(targetLufsKnob);
    targetLufsAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getState(), NMeter::params::targetLufs, targetLufsKnob);

    tpCeilingBtn.getProperties().set("accent", "e05252");
    tpCeilingBtn.setTooltip("Cycle True Peak Ceiling (-1.0 / -2.0 / -0.3 dBTP)");
    tpCeilingBtn.onClick = [this]
    {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::tpCeiling, 0.0f)));
        setParamPlain(processor.getState(), NMeter::params::tpCeiling, static_cast<float>((cur + 1) % NMeter::params::kTpCeilingCount));
        syncDynamicControls();
        repaint();
    };
    addAndMakeVisible(tpCeilingBtn);

    // Card 2: Reference Player controls
    loadRefBtn.getProperties().set("accent", "4ea8e8");
    loadRefBtn.onClick = [this] { promptLoadReferenceFile(); };
    addAndMakeVisible(loadRefBtn);

    refAbBtn.getProperties().set("accent", "4ea8e8");
    refAbBtn.getProperties().set("solidOn", true);
    refPlayBtn.getProperties().set("accent", "42c288");
    refLoopBtn.getProperties().set("accent", "eab354");
    refSyncBtn.getProperties().set("accent", "42b8d4");
    refSyncBtn.setTooltip("Sync Reference playback & position to DAW Transport Play/Stop");
    refMatchBtn.getProperties().set("accent", "eab354");
    refMatchBtn.setTooltip("Match Reference loudness to Live Mix using real-time Short-Term LUFS (locks on A/B)");
    showRefSpecBtn.getProperties().set("accent", "4ea8e8");

    addAndMakeVisible(refAbBtn);
    addAndMakeVisible(refPlayBtn);
    addAndMakeVisible(refLoopBtn);
    addAndMakeVisible(refSyncBtn);
    addAndMakeVisible(refMatchBtn);
    addAndMakeVisible(showRefSpecBtn);

    refAbAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NMeter::params::refAb, refAbBtn);
    refPlayAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NMeter::params::refPlay, refPlayBtn);
    refLoopAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NMeter::params::refLoop, refLoopBtn);
    refSyncAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NMeter::params::refSync, refSyncBtn);
    refMatchAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NMeter::params::refMatch, refMatchBtn);
    showRefSpecAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NMeter::params::showRefSpec, showRefSpecBtn);

    refSetABtn.getProperties().set("accent", "eab354");
    refSetABtn.setTooltip("Set Reference Loop A marker at current playhead");
    refSetABtn.onClick = [this]
    {
        if (latestMeters.refLoaded)
            processor.getDspMutable().setRefLoopA(latestMeters.refProgress);
    };
    refSetBBtn.getProperties().set("accent", "eab354");
    refSetBBtn.setTooltip("Set Reference Loop B marker at current playhead");
    refSetBBtn.onClick = [this]
    {
        if (latestMeters.refLoaded)
            processor.getDspMutable().setRefLoopB(latestMeters.refProgress);
    };
    refClrLoopBtn.setTooltip("Clear Reference Loop A/B region");
    refClrLoopBtn.onClick = [this]
    {
        processor.getDspMutable().clearRefLoopRegion();
    };
    addAndMakeVisible(refSetABtn);
    addAndMakeVisible(refSetBBtn);
    addAndMakeVisible(refClrLoopBtn);

    nbundle::configureRotary(refGainKnob, "4ea8e8", true, 0.0);
    addAndMakeVisible(refGainKnob);
    refGainAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getState(), NMeter::params::refGain, refGainKnob);

    // Card 3: Monitor Check
    for (int i = 0; i < NMeter::params::kAuditionBandCount; ++i)
    {
        auto& btn = auditionBtns[static_cast<size_t>(i)];
        btn.setButtonText(NMeter::params::kAuditionBandNames[static_cast<size_t>(i)]);
        btn.getProperties().set("accent", "42c288");
        btn.getProperties().set("solidOn", true);
        btn.onClick = [this, i]
        {
            setParamPlain(processor.getState(), NMeter::params::auditionBand, static_cast<float>(i));
            syncDynamicControls();
        };
        addAndMakeVisible(btn);
    }

    const std::array<const char*, NMeter::params::kTonalTargetCount> shortTonal { "MOD", "MST", "CLB", "WRM", "OFF" };
    for (int i = 0; i < NMeter::params::kTonalTargetCount; ++i)
    {
        auto& btn = tonalBtns[static_cast<size_t>(i)];
        btn.setButtonText(shortTonal[static_cast<size_t>(i)]);
        btn.setTooltip(juce::String("Tonal Balance Target: ") + NMeter::params::kTonalTargetNames[static_cast<size_t>(i)]);
        btn.getProperties().set("accent", "eab354");
        btn.onClick = [this, i]
        {
            setParamPlain(processor.getState(), NMeter::params::tonalTarget, static_cast<float>(i));
            syncDynamicControls();
            spectrumDisplay.repaint();
        };
        addAndMakeVisible(btn);
    }

    slopeBtn.onClick = [this]
    {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::fftSlope, 2.0f)));
        setParamPlain(processor.getState(), NMeter::params::fftSlope, static_cast<float>((cur + 1) % NMeter::params::kSlopeCount));
        syncDynamicControls();
    };
    speedBtn.onClick = [this]
    {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::fftSpeed, 1.0f)));
        setParamPlain(processor.getState(), NMeter::params::fftSpeed, static_cast<float>((cur + 1) % NMeter::params::kSpeedCount));
        syncDynamicControls();
    };
    peakHoldBtn.getProperties().set("accent", "eab354");
    msSpecBtn.getProperties().set("accent", "c78cff");
    msSpecBtn.setTooltip("Overlay Side 4096-pt FFT spectrum over Mid spectrum");
    historyBtn.getProperties().set("accent", "eab354");
    historyBtn.setTooltip("Toggle OLED between 4096-pt Spectrum and 30s Loudness/TP History");
    historyBtn.onClick = [this]
    {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::displayMode, 0.0f)));
        setParamPlain(processor.getState(), NMeter::params::displayMode, static_cast<float>((cur + 1) % NMeter::params::kDisplayModeCount));
        syncDynamicControls();
        spectrumDisplay.repaint();
    };

    addAndMakeVisible(slopeBtn);
    addAndMakeVisible(speedBtn);
    addAndMakeVisible(peakHoldBtn);
    addAndMakeVisible(msSpecBtn);
    addAndMakeVisible(historyBtn);

    peakHoldAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NMeter::params::peakHold, peakHoldBtn);
    msSpecAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NMeter::params::showMsSpec, msSpecBtn);

    // Preset Browser overlay (added last!)
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nMeter";
    adapter.filePatterns = "*.xml";
    adapter.listPresets = [this]() -> std::vector<nbundle::PresetEntry>
    {
        std::vector<nbundle::PresetEntry> out;
        const int count = static_cast<int>(NMeter::presets::kFactoryPresets.size());
        for (int i = 0; i < count; ++i)
        {
            const auto& fp = NMeter::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = fp.name;
            e.category = fp.category;
            e.isUser = false;
            e.factoryIndex = i;
            out.push_back(std::move(e));
        }

        const auto dir = getUserPresetsDir();
        if (dir.isDirectory())
        {
            for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.xml"))
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                e.name = f.getFileNameWithoutExtension();
                e.category = nbundle::PresetBrowser::kUserCategory;
                e.isUser = true;
                e.file = f;
                out.push_back(std::move(e));
            }
        }
        return out;
    };
    adapter.getCurrentKey = [this]() -> juce::String
    {
        return "factory:" + juce::String(processor.getCurrentProgram());
    };
    adapter.loadPreset = [this](const nbundle::PresetEntry& entry, juce::String& statusOut) -> bool
    {
        if (entry.isUser)
        {
            const bool ok = processor.loadPresetFromFile(entry.file);
            statusOut = ok ? ("Loaded " + entry.name) : "Failed to load user preset.";
            return ok;
        }
        processor.setCurrentProgram(entry.factoryIndex);
        statusOut = "Loaded " + entry.name;
        return true;
    };
    adapter.onSaveAs = [this] { promptSaveUserPreset(); };
    adapter.onInit = [this] { processor.setCurrentProgram(0); };
    adapter.importPreset = [this](const juce::File& f, juce::String& statusOut) -> bool
    {
        const bool ok = processor.loadPresetFromFile(f);
        statusOut = ok ? ("Imported " + f.getFileNameWithoutExtension()) : "Invalid preset file.";
        return ok;
    };
    adapter.getUserDirectory = [this]() { return getUserPresetsDir(); };
    adapter.onPresetChanged = [this] { syncPresetUi(); };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    const float savedScale = nbundle::loadSavedUiScale("nMeter", 1.0f);
    setSize(kBaseWidth, kBaseHeight);
    applyUiScale(nbundle::nearestScaleIndex(savedScale, kUiScales), false);
    syncPresetUi();
    syncDynamicControls();
    startTimerHz(30);
}

NMeterAudioProcessorEditor::~NMeterAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void NMeterAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, static_cast<int>(kUiScales.size()) - 1);
    const float sc = kUiScales[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    setScaleFactor(sc);
    if (persist)
        nbundle::saveUiScale("nMeter", sc);
}

void NMeterAudioProcessorEditor::syncPresetUi()
{
    const int idx = processor.getCurrentProgram();
    juce::String cat = "Studio";
    if (idx >= 0 && idx < static_cast<int>(NMeter::presets::kFactoryPresets.size()))
        cat = NMeter::presets::kFactoryPresets[static_cast<size_t>(idx)].category;

    presetDisplay.setContent("FACTORY", processor.getCurrentPresetName(), cat, nbundle::theme::kGold);
    syncDynamicControls();
}

void NMeterAudioProcessorEditor::syncDynamicControls()
{
    const bool isB = processor.isSlotBActive();
    slotABtn.setToggleState(!isB, juce::dontSendNotification);
    slotBBtn.setToggleState(isB, juce::dontSendNotification);

    // Sync Delivery Target Presets & TP Ceiling button
    const float curTarget = getParamPlain(processor.getState(), NMeter::params::targetLufs, -14.0f);
    const int tpIdx = juce::jlimit(0, NMeter::params::kTpCeilingCount - 1,
                                   static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::tpCeiling, 0.0f))));
    const std::array<const char*, 3> tpShort { "TP -1.0", "TP -2.0", "TP -0.3" };
    tpCeilingBtn.setButtonText(tpShort[static_cast<size_t>(tpIdx)]);

    int matchedPreset = 4; // CUSTOM
    for (int i = 0; i < 4; ++i)
    {
        if (std::abs(curTarget - kDeliveryPresets[static_cast<size_t>(i)].lufs) < 0.05f
            && tpIdx == kDeliveryPresets[static_cast<size_t>(i)].tpCeilingIdx)
        {
            matchedPreset = i;
            break;
        }
    }
    for (int i = 0; i < 5; ++i)
        deliveryPresetBtns[static_cast<size_t>(i)].setToggleState(i == matchedPreset, juce::dontSendNotification);

    const int audIdx = juce::jlimit(0, NMeter::params::kAuditionBandCount - 1,
                                    static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::auditionBand, 0.0f))));
    for (int i = 0; i < NMeter::params::kAuditionBandCount; ++i)
        auditionBtns[static_cast<size_t>(i)].setToggleState(i == audIdx, juce::dontSendNotification);

    const int tonIdx = juce::jlimit(0, NMeter::params::kTonalTargetCount - 1,
                                    static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::tonalTarget, 0.0f))));
    for (int i = 0; i < NMeter::params::kTonalTargetCount; ++i)
        tonalBtns[static_cast<size_t>(i)].setToggleState(i == tonIdx, juce::dontSendNotification);

    const int slopeIdx = juce::jlimit(0, NMeter::params::kSlopeCount - 1,
                                      static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::fftSlope, 2.0f))));
    const std::array<const char*, 3> slopeShort { "0 dB", "3 dB", "4.5 dB" };
    slopeBtn.setButtonText(slopeShort[static_cast<size_t>(slopeIdx)]);

    const int speedIdx = juce::jlimit(0, NMeter::params::kSpeedCount - 1,
                                      static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::fftSpeed, 1.0f))));
    const std::array<const char*, 3> spdShort { "FST", "MED", "SLW" };
    speedBtn.setButtonText(spdShort[static_cast<size_t>(speedIdx)]);

    const int modeIdx = juce::jlimit(0, NMeter::params::kDisplayModeCount - 1,
                                     static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::displayMode, 0.0f))));
    historyBtn.setToggleState(modeIdx == 1, juce::dontSendNotification);

    refSetABtn.setToggleState(latestMeters.refLoopRegionActive, juce::dontSendNotification);
    refSetBBtn.setToggleState(latestMeters.refLoopRegionActive, juce::dontSendNotification);
}

void NMeterAudioProcessorEditor::refreshVisualsNow()
{
    const int slopeIdx = juce::jlimit(0, NMeter::params::kSlopeCount - 1,
                                      static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::fftSlope, 2.0f))));
    const int speedIdx = juce::jlimit(0, NMeter::params::kSpeedCount - 1,
                                      static_cast<int>(std::lround(getParamPlain(processor.getState(), NMeter::params::fftSpeed, 1.0f))));
    const bool holdOn = getParamPlain(processor.getState(), NMeter::params::peakHold, 1.0f) > 0.5f;
    const bool showMs = getParamPlain(processor.getState(), NMeter::params::showMsSpec, 0.0f) > 0.5f;

    latestMeters = processor.getDsp().getMeterSnapshot();
    processor.getDspMutable().pullVisualData(latestVisual, slopeIndexToDbPerOct(slopeIdx), speedIdx, holdOn, showMs);

    spectrumDisplay.updateData(latestVisual, latestMeters);
    goniometerDisplay.updateData(latestVisual, latestMeters);
    meterBridge.setLevels(latestMeters.rmsL, latestMeters.rmsR,
                          latestMeters.outRmsL, latestMeters.outRmsR,
                          0.0f, false);
    syncDynamicControls();
    repaint();
}

void NMeterAudioProcessorEditor::timerCallback()
{
    refreshVisualsNow();
}

void NMeterAudioProcessorEditor::seekRefBarFromX(int mouseX)
{
    if (!latestMeters.refLoaded || refTrackBarRect.getWidth() <= 8)
        return;
    const float norm = std::clamp(
        static_cast<float>(mouseX - (refTrackBarRect.getX() + 4)) / static_cast<float>(refTrackBarRect.getWidth() - 8),
        0.0f, 1.0f);
    processor.getDspMutable().seekReference(norm);
}

void NMeterAudioProcessorEditor::mouseDown(const juce::MouseEvent& e)
{
    if (latestMeters.refLoaded && refTrackBarRect.contains(e.getPosition()))
    {
        const float norm = std::clamp(
            static_cast<float>(e.x - (refTrackBarRect.getX() + 4)) / static_cast<float>(std::max(1, refTrackBarRect.getWidth() - 8)),
            0.0f, 1.0f);

        if (e.mods.isRightButtonDown() || e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem(1, "Set Loop A Here");
            menu.addItem(2, "Set Loop B Here");
            menu.addSeparator();
            menu.addItem(3, "Clear Loop A/B", latestMeters.refLoopRegionActive);
            juce::Component::SafePointer<NMeterAudioProcessorEditor> safeThis(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                               [safeThis, norm](int result)
                               {
                                   if (safeThis == nullptr)
                                       return;
                                   if (result == 1)      safeThis->processor.getDspMutable().setRefLoopA(norm);
                                   else if (result == 2) safeThis->processor.getDspMutable().setRefLoopB(norm);
                                   else if (result == 3) safeThis->processor.getDspMutable().clearRefLoopRegion();
                               });
            return;
        }

        scrubbingRefBar = true;
        seekRefBarFromX(e.x);
        return;
    }
    AudioProcessorEditor::mouseDown(e);
}

void NMeterAudioProcessorEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (scrubbingRefBar)
    {
        seekRefBarFromX(e.x);
        return;
    }
    AudioProcessorEditor::mouseDrag(e);
}

void NMeterAudioProcessorEditor::mouseUp(const juce::MouseEvent& e)
{
    scrubbingRefBar = false;
    AudioProcessorEditor::mouseUp(e);
}

juce::File NMeterAudioProcessorEditor::getUserPresetsDir() const
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nMeter")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NMeterAudioProcessorEditor::promptSaveUserPreset()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nMeter Preset", getUserPresetsDir(), "*.xml");
    juce::Component::SafePointer<NMeterAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f != juce::File())
                                 {
                                     if (!f.hasFileExtension(".xml"))
                                         f = f.withFileExtension(".xml");
                                     if (safeThis->processor.savePresetToFile(f))
                                         safeThis->syncPresetUi();
                                 }
                             });
}

void NMeterAudioProcessorEditor::promptLoadReferenceFile()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Load Reference Audio Track",
        juce::File::getSpecialLocation(juce::File::userMusicDirectory),
        "*.wav;*.aif;*.aiff;*.flac;*.mp3");
    juce::Component::SafePointer<NMeterAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f.existsAsFile())
                                     safeThis->processor.getDspMutable().loadReferenceFileAsync(f);
                             });
}

void NMeterAudioProcessorEditor::resized()
{
    // Top bar (48 px)
    powerBtn.setBounds(170, 12, 26, 24);
    prevPresetBtn.setBounds(212, 12, 24, 24);
    presetDisplay.setBounds(240, 11, 316, 26);
    nextPresetBtn.setBounds(560, 12, 24, 24);
    savePresetBtn.setBounds(590, 12, 52, 24);

    slotABtn.setBounds(796, 12, 28, 24);
    copyAbBtn.setBounds(828, 12, 24, 24);
    slotBBtn.setBounds(856, 12, 28, 24);

    resetBtn.setBounds(978, 12, 68, 24);
    scaleBtn.setBounds(1056, 12, 72, 24);

    // Upper deck (y = 56, h = 342)
    spectrumDisplay.setBounds(12, 56, 772, 342);
    goniometerDisplay.setBounds(794, 56, 256, 342);
    meterBridge.setBounds(1058, 56, 70, 342);

    // Lower deck cards (y = 408, h = 200)
    cardLoudness  = { 12,  408, 446, 200 };
    cardRefPlayer = { 468, 408, 368, 200 };
    cardMonitor   = { 846, 408, 282, 200 };

    // Card 1: Loudness & Dynamics
    {
        const int lx = cardLoudness.getX() + 12;
        const int py = cardLoudness.getY() + 28;
        const int totalW = cardLoudness.getWidth() - 24;
        const int gap = 4;
        const int pw = (totalW - gap * 4) / 5;
        for (int i = 0; i < 5; ++i)
            deliveryPresetBtns[static_cast<size_t>(i)].setBounds(lx + i * (pw + gap), py, pw, 19);

        targetLufsKnob.setBounds(cardLoudness.getRight() - 78, cardLoudness.getY() + 72, 56, 56);
        tpCeilingBtn.setBounds(cardLoudness.getRight() - 86, cardLoudness.getY() + 163, 74, 24);
    }

    // Card 2: Reference Player
    {
        const int rx = cardRefPlayer.getX() + 12;
        const int ry = cardRefPlayer.getY() + 30;
        const int rw = cardRefPlayer.getWidth() - 24;
        loadRefBtn.setBounds(rx, ry, 72, 28);
        refTrackBarRect = { rx + 78, ry, rw - 78, 28 };

        // 6 buttons across rw (344 px): REF A/B, PLAY, LOOP, SYNC, MATCH, SPEC
        const int btnRowY = ry + 34;
        const int bgap = 4;
        const int wAb = 62, wPlay = 48, wLoop = 48, wSync = 48, wMatch = 56;
        const int wSpec = rw - (wAb + wPlay + wLoop + wSync + wMatch + bgap * 5);
        int bx = rx;
        refAbBtn.setBounds(bx, btnRowY, wAb, 24);       bx += wAb + bgap;
        refPlayBtn.setBounds(bx, btnRowY, wPlay, 24);   bx += wPlay + bgap;
        refLoopBtn.setBounds(bx, btnRowY, wLoop, 24);   bx += wLoop + bgap;
        refSyncBtn.setBounds(bx, btnRowY, wSync, 24);   bx += wSync + bgap;
        refMatchBtn.setBounds(bx, btnRowY, wMatch, 24); bx += wMatch + bgap;
        showRefSpecBtn.setBounds(bx, btnRowY, wSpec, 24);

        // Bottom area: REF GAIN knob on left, Loop A/B strip + Status Box on right
        refGainKnob.setBounds(rx + 10, btnRowY + 46, 54, 54);

        const int sx = rx + 82;
        const int sw = rw - 82;
        const int loopRowY = btnRowY + 30;
        const int lgap = 4;
        const int lw = (sw - lgap * 2) / 3;
        refSetABtn.setBounds(sx, loopRowY, lw, 20);
        refSetBBtn.setBounds(sx + lw + lgap, loopRowY, lw, 20);
        refClrLoopBtn.setBounds(sx + (lw + lgap) * 2, loopRowY, sw - (lw + lgap) * 2, 20);

        refStatusBoxRect = { sx, loopRowY + 24, sw, 72 };
    }

    // Card 3: Monitor Check
    {
        const int mx = cardMonitor.getX() + 12;
        const int my = cardMonitor.getY() + 34;
        const int mw = cardMonitor.getWidth() - 24;

        // 6 Audition Band buttons (3x2)
        const int abW = (mw - 10) / 3;
        for (int i = 0; i < 6; ++i)
        {
            const int col = i % 3;
            const int row = i / 3;
            auditionBtns[static_cast<size_t>(i)].setBounds(mx + col * (abW + 5), my + row * 28, abW, 24);
        }

        // 5 Tonal Target buttons
        const int ty = my + 74;
        const int tw = (mw - 16) / 5;
        for (int i = 0; i < 5; ++i)
            tonalBtns[static_cast<size_t>(i)].setBounds(mx + i * (tw + 4), ty, tw, 24);

        // Bottom Analyzer row: Slope, Speed, Hold, M/S, HIST (total = mw = 258 px)
        const int ay = ty + 42;
        const int agap = 4;
        const int wSlope = 58, wSpeed = 42, wHold = 46, wMs = 42;
        const int wHist = mw - (wSlope + wSpeed + wHold + wMs + agap * 4);
        int ax = mx;
        slopeBtn.setBounds(ax, ay, wSlope, 26);    ax += wSlope + agap;
        speedBtn.setBounds(ax, ay, wSpeed, 26);    ax += wSpeed + agap;
        peakHoldBtn.setBounds(ax, ay, wHold, 26);  ax += wHold + agap;
        msSpecBtn.setBounds(ax, ay, wMs, 26);      ax += wMs + agap;
        historyBtn.setBounds(ax, ay, wHist, 26);
    }

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseWidth, kBaseHeight);
}

void NMeterAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header bar
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseWidth, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseWidth));

    drawBrandBadge(g, { 14, 4, 150, 40 }, "nMeter", "STUDIO ANALYZER");

    // Draw Lower Deck Cards
    nbundle::drawCard(g, cardLoudness,  "LOUDNESS & DYNAMICS", kGold);
    nbundle::drawCard(g, cardRefPlayer, "REFERENCE PLAYER",    kSky);
    nbundle::drawCard(g, cardMonitor,   "MONITOR CHECK",       kEmerald);

    // ------------------------------------------------------------------------
    // Card 1: Loudness & Dynamics Readout Tiles (with LRA + TP Ceiling/Overs)
    // ------------------------------------------------------------------------
    const float targetLufs = getParamPlain(processor.getState(), NMeter::params::targetLufs, -14.0f);
    const int lx = cardLoudness.getX() + 12;
    const int ly = cardLoudness.getY() + 53;
    const int tileW = 104;
    const int tileH = 65;
    const int gap = 7;

    auto drawTelemetryTile = [&](int col, int row, const juce::String& label,
                                 const juce::String& bigVal, const juce::String& unit,
                                 juce::Colour valCol, float fontSize = 19.0f,
                                 juce::Colour unitCol = kTextDim)
    {
        const juce::Rectangle<float> r(static_cast<float>(lx + col * (tileW + gap)),
                                       static_cast<float>(ly + row * (tileH + gap)),
                                       static_cast<float>(tileW),
                                       static_cast<float>(tileH));
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(r, 5.0f, 1.0f);

        g.setFont(juce::Font(juce::FontOptions(8.2f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(label, r.toNearestInt().withHeight(16).translated(0, 3), juce::Justification::centred);

        g.setFont(juce::Font(juce::FontOptions(fontSize, juce::Font::bold)));
        g.setColour(valCol);
        g.drawFittedText(bigVal, r.toNearestInt().reduced(4, 0).withTrimmedTop(17).withHeight(27),
                         juce::Justification::centred, 1, 0.72f);

        g.setFont(juce::Font(juce::FontOptions(8.2f, unitCol == kRedAlert ? juce::Font::bold : juce::Font::plain)));
        g.setColour(unitCol);
        g.drawText(unit, r.toNearestInt().withTrimmedTop(46).withHeight(14), juce::Justification::centred);
    };

    const float iLufs = latestMeters.integratedLufs;
    juce::Colour intCol = kGold;
    if (iLufs > -65.0f)
    {
        const float diff = iLufs - targetLufs;
        if (std::abs(diff) <= 1.5f) intCol = kEmerald;
        else if (diff > 2.0f)       intCol = kRedAlert;
    }

    const float maxTp = latestMeters.maxTruePeakDb;
    const float ceilDb = latestMeters.tpCeilingDb;
    const juce::Colour tpCol = (maxTp > ceilDb) ? kRedAlert : ((maxTp > ceilDb - 1.0f) ? kAmber : kTextMain);
    const bool hasOvers = latestMeters.tpOverCount > 0;
    const juce::String tpSub = hasOvers
                                   ? (juce::String(latestMeters.tpOverCount) + " OVER" + (latestMeters.tpOverCount == 1 ? "" : "S"))
                                   : ("4x FIR | 0 OVR");

    drawTelemetryTile(0, 0, "MOMENTARY",  fmtLufs(latestMeters.momentaryLufs), "400 ms LUFS", kTextMain);
    drawTelemetryTile(1, 0, "SHORT-TERM", fmtLufs(latestMeters.shortTermLufs), "3.0 s LUFS",  kGold);
    drawTelemetryTile(2, 0, "INTEGRATED", fmtLufs(iLufs),                      latestMeters.monitoringRef ? "REF BS.1770" : "BS.1770 LUFS", intCol);

    drawTelemetryTile(0, 1, "TRUE PEAK",  fmtDbTile(maxTp),                    tpSub, tpCol, 19.0f, hasOvers ? kRedAlert : kTextDim);
    drawTelemetryTile(1, 1, "LRA / PLR",  juce::String(latestMeters.lraLu, 1) + " LU",
                      "PLR " + juce::String(latestMeters.plrDb, 1) + " dB", kCyan, 17.5f);
    drawTelemetryTile(2, 1, "RMS L / R",
                      fmtDbTile(latestMeters.rmsL) + " / " + fmtDbTile(latestMeters.rmsR),
                      "dBFS", kTextMain, 13.5f);

    nbundle::drawKnobReadout(g, targetLufsKnob, "TARGET", juce::String(targetLufs, 1) + " LU");

    // ------------------------------------------------------------------------
    // Card 2: Reference Track Interactive Seek & Loop A/B Bar + Telemetry
    // ------------------------------------------------------------------------
    {
        const auto tr = refTrackBarRect.toFloat();
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(tr, 4.5f);
        g.setColour(latestMeters.refLoaded ? kSky.withAlpha(0.55f) : kCardBorder);
        g.drawRoundedRectangle(tr, 4.5f, 1.0f);

        if (latestMeters.refLoaded)
        {
            const float innerX = tr.getX() + 4.0f;
            const float innerW = tr.getWidth() - 8.0f;

            // Loop A/B highlighted region
            if (latestMeters.refLoopRegionActive && latestMeters.refLoopEnd > latestMeters.refLoopStart + 0.005f)
            {
                const float ax = innerX + innerW * std::clamp(latestMeters.refLoopStart, 0.0f, 1.0f);
                const float bx = innerX + innerW * std::clamp(latestMeters.refLoopEnd, 0.0f, 1.0f);
                g.setColour(kGold.withAlpha(0.16f));
                g.fillRect(ax, tr.getY() + 2.0f, std::max(2.0f, bx - ax), tr.getHeight() - 4.0f);
                g.setColour(kGold.withAlpha(0.85f));
                g.drawVerticalLine(juce::roundToInt(ax), tr.getY() + 2.0f, tr.getBottom() - 2.0f);
                g.drawVerticalLine(juce::roundToInt(bx), tr.getY() + 2.0f, tr.getBottom() - 2.0f);
            }

            const juce::String trackName = processor.getDsp().getReferenceTrackName();
            const juce::String info = trackName + "  (" + fmtLufs(latestMeters.refLufs) + " LUFS)";
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
            g.setColour(kTextMain);
            g.drawFittedText(info, refTrackBarRect.reduced(8, 2).withTrimmedBottom(6), juce::Justification::centredLeft, 1);

            // Interactive scrub / progress bar along bottom edge
            const float prog = std::clamp(latestMeters.refProgress, 0.0f, 1.0f);
            const float progW = innerW * prog;
            g.setColour(kSky.withAlpha(0.22f));
            g.fillRoundedRectangle(innerX, tr.getBottom() - 5.5f, innerW, 3.0f, 1.5f);
            g.setColour(kSky);
            g.fillRoundedRectangle(innerX, tr.getBottom() - 5.5f, std::max(2.0f, progW), 3.0f, 1.5f);

            // Playhead needle
            const float px = innerX + progW;
            g.setColour(kTextMain.withAlpha(0.9f));
            g.fillEllipse(px - 2.5f, tr.getBottom() - 6.5f, 5.0f, 5.0f);
        }
        else
        {
            g.setFont(juce::Font(juce::FontOptions(9.5f)));
            g.setColour(kTextDim);
            g.drawText("No Reference Loaded (Click to Seek / Right-Click A-B)", refTrackBarRect.reduced(8, 0),
                       juce::Justification::centredLeft);
        }

        const float rg = getParamPlain(processor.getState(), NMeter::params::refGain, 0.0f);
        nbundle::drawKnobReadout(g, refGainKnob, "REF GAIN", nbundle::fmtDb(rg, true));

        // Status box
        const auto sr = refStatusBoxRect.toFloat();
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(sr, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(sr, 5.0f, 1.0f);

        const bool matchOn = getParamPlain(processor.getState(), NMeter::params::refMatch, 1.0f) > 0.5f;
        g.setFont(juce::Font(juce::FontOptions(8.8f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("SOURCE", refStatusBoxRect.getX() + 10, refStatusBoxRect.getY() + 7, 90, 14, juce::Justification::centredLeft);
        g.setColour(latestMeters.monitoringRef ? kSky : kGold);
        g.drawText(latestMeters.monitoringRef ? "REFERENCE" : "LIVE MIX",
                   refStatusBoxRect.getRight() - 126, refStatusBoxRect.getY() + 7, 116, 14, juce::Justification::centredRight);

        g.setColour(kTextMuted);
        g.drawText("ST MATCH", refStatusBoxRect.getX() + 10, refStatusBoxRect.getY() + 28, 90, 14, juce::Justification::centredLeft);
        g.setColour(matchOn && latestMeters.refLoaded ? kEmerald : kTextDim);
        juce::String matchStr = matchOn ? "ARMED" : "OFF";
        if (matchOn && latestMeters.refLoaded)
            matchStr = (latestMeters.monitoringRef ? "LOCK " : "") + nbundle::fmtDb(latestMeters.matchDeltaDb, true);
        g.drawText(matchStr, refStatusBoxRect.getRight() - 126, refStatusBoxRect.getY() + 28, 116, 14, juce::Justification::centredRight);

        g.setColour(kTextMuted);
        g.drawText("REF ST / INT", refStatusBoxRect.getX() + 10, refStatusBoxRect.getY() + 49, 96, 14, juce::Justification::centredLeft);
        g.setColour(latestMeters.refLoaded ? kSky : kTextDim);
        const juce::String refLoudStr = latestMeters.refLoaded
                                            ? (fmtLufs(latestMeters.refShortTermLufs) + " / " + fmtLufs(latestMeters.refLufs))
                                            : "--";
        g.drawText(refLoudStr, refStatusBoxRect.getRight() - 126, refStatusBoxRect.getY() + 49, 116, 14, juce::Justification::centredRight);
    }

    // ------------------------------------------------------------------------
    // Card 3: Monitor Check Section Labels
    // ------------------------------------------------------------------------
    {
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextDim);
        g.drawText("TONAL BALANCE TARGET", cardMonitor.getX() + 12, cardMonitor.getY() + 94, 180, 12, juce::Justification::centredLeft);
        g.drawText("SLOPE / SPD / HOLD / M/S / HIST", cardMonitor.getX() + 12, cardMonitor.getY() + 136, 240, 12, juce::Justification::centredLeft);
    }
}

#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseW = 1040;
constexpr int kBaseH = 620;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };
constexpr std::array<const char*, 4> kTraceHex { "4ea8e8", "42c288", "c78cff", "f0a038" };

juce::Colour traceColour(int slot) noexcept
{
    using namespace nbundle::theme;
    switch (slot & 3)
    {
        case 0: return kSky;
        case 1: return kEmerald;
        case 2: return kModAccent;
        default: return kAmber;
    }
}

juce::String fmtSignedMs(double ms)
{
    const juce::String sign = (ms > 0.005) ? "+" : "";
    return sign + juce::String(ms, 2) + " ms";
}

juce::String fmtSignedSamples(double smpl)
{
    const juce::String sign = (smpl > 0.02) ? "+" : "";
    return sign + juce::String(smpl, 1) + " smp";
}

float freqToNormX(double hz) noexcept
{
    const double c = std::clamp(hz, 20.0, 20000.0);
    return static_cast<float>(std::log10(c / 20.0) / 3.0); // log10(20000/20) = 3.0 decades
}

double normXToFreq(float normX) noexcept
{
    const double n = std::clamp(static_cast<double>(normX), 0.0, 1.0);
    return 20.0 * std::pow(10.0, n * 3.0);
}

float sampleGridAtFreq(const std::array<float, NRass::kNumFreqBins>& arr, double hz) noexcept
{
    const float fIdx = NRass::freqHzToBinFloat(hz);
    const int i0 = std::clamp(static_cast<int>(std::floor(fIdx)), 0, NRass::kNumFreqBins - 1);
    const int i1 = std::min(NRass::kNumFreqBins - 1, i0 + 1);
    const float t = fIdx - static_cast<float>(i0);
    return arr[static_cast<size_t>(i0)] * (1.0f - t) + arr[static_cast<size_t>(i1)] * t;
}

// Builds a silky-smooth Catmull-Rom cubic Bezier curve from 1/48-octave points (decimated every `stride` bins)
void buildSmoothCurve(const std::vector<juce::Point<float>>& pts, juce::Path& outLine,
                      juce::Path* outFill = nullptr, float fillBottomY = 0.0f)
{
    outLine.clear();
    if (outFill != nullptr)
        outFill->clear();
    const int n = static_cast<int>(pts.size());
    if (n < 2)
        return;

    outLine.startNewSubPath(pts[0]);
    if (outFill != nullptr)
    {
        outFill->startNewSubPath(pts[0].x, fillBottomY);
        outFill->lineTo(pts[0]);
    }

    for (int i = 0; i < n - 1; ++i)
    {
        const auto p0 = pts[static_cast<size_t>(std::max(0, i - 1))];
        const auto p1 = pts[static_cast<size_t>(i)];
        const auto p2 = pts[static_cast<size_t>(i + 1)];
        const auto p3 = pts[static_cast<size_t>(std::min(n - 1, i + 2))];

        constexpr float kTension = 1.0f / 6.0f;
        const juce::Point<float> c1(p1.x + (p2.x - p0.x) * kTension, p1.y + (p2.y - p0.y) * kTension);
        const juce::Point<float> c2(p2.x - (p3.x - p1.x) * kTension, p2.y - (p3.y - p1.y) * kTension);

        outLine.cubicTo(c1, c2, p2);
        if (outFill != nullptr)
            outFill->cubicTo(c1, c2, p2);
    }

    if (outFill != nullptr)
    {
        outFill->lineTo(pts.back().x, fillBottomY);
        outFill->closeSubPath();
    }
}
} // namespace

//==============================================================================
// RassOledDisplay
//==============================================================================
RassOledDisplay::RassOledDisplay(NRassAudioProcessor& proc)
    : processor(proc),
      spectroImage(juce::Image::ARGB, NRass::kSpectroCols, NRass::kSpectroHistory, true)
{
    rebuildXCoords();

    // Visual order puts MIX SPECTRUM (viewMode=4) right first, followed by TRANSFER FN (0), RTA+SPECTRO (1), LIVE IR (2), SPL+LEQ (3)
    static constexpr std::array<int, 5> kTabModes { 4, 0, 1, 2, 3 };
    const std::array<const char*, 5> tabLabels  { "MIX SPECTRUM", "TRANSFER FN", "RTA + SPECTRO", "LIVE IR / ETC", "SPL + LEQ" };
    const std::array<const char*, 5> tabAccents { "eab354",       "eab354",      "4ea8e8",        "42b8d4",        "42c288" };

    for (int i = 0; i < NRass::params::kViewModeCount; ++i)
    {
        auto& b = viewTabs[static_cast<size_t>(i)];
        const int targetMode = kTabModes[static_cast<size_t>(i)];
        b.setButtonText(tabLabels[static_cast<size_t>(i)]);
        b.getProperties().set("accent", tabAccents[static_cast<size_t>(i)]);
        b.onClick = [this, targetMode]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kViewMode, static_cast<float>(targetMode));
            repaint();
        };
        addAndMakeVisible(b);
    }
}

void RassOledDisplay::rebuildXCoords()
{
    for (int i = 0; i < NRass::kNumFreqBins; ++i)
        binNormX[static_cast<size_t>(i)] = freqToNormX(NRass::binToFreqHz(i));
}

juce::Colour RassOledDisplay::heatColour(uint8_t val) noexcept
{
    using namespace nbundle::theme;
    const float t = static_cast<float>(val) / 255.0f;
    if (t < 0.18f)
        return kSurfaceWell.interpolatedWith(juce::Colour(0xff102238), t / 0.18f);
    if (t < 0.42f)
        return juce::Colour(0xff102238).interpolatedWith(kSky.darker(0.15f), (t - 0.18f) / 0.24f);
    if (t < 0.68f)
        return kSky.darker(0.15f).interpolatedWith(kEmerald, (t - 0.42f) / 0.26f);
    if (t < 0.86f)
        return kEmerald.interpolatedWith(kGold, (t - 0.68f) / 0.18f);
    return kGold.interpolatedWith(kCoral.brighter(0.15f), (t - 0.86f) / 0.14f);
}

juce::String RassOledDisplay::freqToNoteName(double hz)
{
    if (hz < 16.0 || !std::isfinite(hz))
        return {};
    static constexpr std::array<const char*, 12> kNotes {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const int midi = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(hz / 440.0)));
    const int noteIdx = ((midi % 12) + 12) % 12;
    const int octave = (midi / 12) - 1;
    return juce::String(kNotes[static_cast<size_t>(noteIdx)]) + juce::String(octave);
}

void RassOledDisplay::updateSpectroImage()
{
    if (spectroWriteRow == lastPaintedSpectroRow)
        return;
    lastPaintedSpectroRow = spectroWriteRow;

    juce::Image::BitmapData bmp(spectroImage, juce::Image::BitmapData::writeOnly);
    for (int row = 0; row < NRass::kSpectroHistory; ++row)
    {
        // Newest row at top (y = 0), scrolling downward in waterfall history
        const int srcRow = (spectroWriteRow - 1 - row + NRass::kSpectroHistory) % NRass::kSpectroHistory;
        const int base = srcRow * NRass::kSpectroCols;
        for (int col = 0; col < NRass::kSpectroCols; ++col)
            bmp.setPixelColour(col, row, heatColour(spectroRaw[static_cast<size_t>(base + col)]));
    }
}

void RassOledDisplay::updateData(const NRass::AnalysisSnapshot& snap)
{
    static constexpr std::array<int, 5> kTabModes { 4, 0, 1, 2, 3 };
    latest = snap;
    const int viewMode = nbundle::dsp::loadInt(processor.getState(), NRass::params::kViewMode, 0);
    for (int i = 0; i < NRass::params::kViewModeCount; ++i)
        viewTabs[static_cast<size_t>(i)].setToggleState(kTabModes[static_cast<size_t>(i)] == viewMode, juce::dontSendNotification);

    if (viewMode == 1)
    {
        processor.getEngine().getSpectrograph(spectroRaw, spectroWriteRow);
        updateSpectroImage();
    }
    repaint();
}

void RassOledDisplay::resized()
{
    const int tabW = 86;
    const int gap = 3;
    int x = getWidth() - 10 - (tabW * NRass::params::kViewModeCount + gap * (NRass::params::kViewModeCount - 1));
    for (int i = 0; i < NRass::params::kViewModeCount; ++i)
    {
        viewTabs[static_cast<size_t>(i)].setBounds(x, 6, tabW, 20);
        x += tabW + gap;
    }
}

void RassOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    hoverPos = e.position;
    hoverActive = (e.position.y >= 32.0f);
    repaint();
}

void RassOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    mouseMove(e);
}

void RassOledDisplay::mouseExit(const juce::MouseEvent&)
{
    hoverActive = false;
    repaint();
}

void RassOledDisplay::setPreviewHover(float normPlotX)
{
    if (normPlotX < 0.0f)
    {
        hoverActive = false;
    }
    else
    {
        const float plotL = 46.0f;
        const float plotR = static_cast<float>(getWidth()) - 44.0f;
        hoverPos = { plotL + std::clamp(normPlotX, 0.0f, 1.0f) * std::max(10.0f, plotR - plotL), 90.0f };
        hoverActive = true;
    }
    repaint();
}

void RassOledDisplay::drawFreqGrid(juce::Graphics& g, juce::Rectangle<float> r, bool drawLabels) const
{
    using namespace nbundle::theme;
    static constexpr std::array<double, 10> kMajorFreqs {
        31.5, 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0
    };
    static constexpr std::array<const char*, 10> kMajorLabels {
        "31.5", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"
    };

    // Minor logarithmic grid lines
    g.setColour(kCardBorder.withAlpha(0.28f));
    for (double base : { 10.0, 100.0, 1000.0, 10000.0 })
    {
        for (int mult = 2; mult <= 9; ++mult)
        {
            const double f = base * static_cast<double>(mult);
            if (f <= 20.0 || f >= 20000.0)
                continue;
            const float x = r.getX() + freqToNormX(f) * r.getWidth();
            g.drawVerticalLine(juce::roundToInt(x), r.getY(), r.getBottom());
        }
    }

    g.setFont(makeMonoFont(8.5f));
    for (size_t i = 0; i < kMajorFreqs.size(); ++i)
    {
        const float x = r.getX() + freqToNormX(kMajorFreqs[i]) * r.getWidth();
        const bool is1k = (i == 5);
        g.setColour(kCardBorder.withAlpha(is1k ? 0.72f : 0.45f));
        g.drawVerticalLine(juce::roundToInt(x), r.getY(), r.getBottom());

        if (drawLabels)
        {
            g.setColour(is1k ? kGold.withAlpha(0.9f) : kTextDim);
            g.drawText(kMajorLabels[i], juce::roundToInt(x - 18.0f), juce::roundToInt(r.getBottom() + 1.0f),
                       36, 12, juce::Justification::centred);
        }
    }
}

void RassOledDisplay::paintMixSpectrum(juce::Graphics& g, juce::Rectangle<float> area)
{
    using namespace nbundle::theme;
    const float padL = 36.0f;
    const float padR = 12.0f;
    const float corrH = 44.0f;
    const float gapH  = 14.0f;
    const float specH = area.getHeight() - corrH - gapH - 13.0f;

    const juce::Rectangle<float> specRect(area.getX() + padL, area.getY() + 2.0f,
                                          area.getWidth() - padL - padR, specH);
    const juce::Rectangle<float> corrRect(area.getX() + padL, specRect.getBottom() + gapH,
                                          area.getWidth() - padL - padR, corrH);

    g.setColour(kBgObsidian.withAlpha(0.58f));
    g.fillRoundedRectangle(specRect, 4.0f);
    g.fillRoundedRectangle(corrRect, 4.0f);

    drawFreqGrid(g, specRect, true);
    drawFreqGrid(g, corrRect, true);

    constexpr float minDb = -78.0f;
    constexpr float maxDb = -6.0f;
    auto dbToY = [&](float db) noexcept
    {
        const float norm = (std::clamp(db, minDb, maxDb) - minDb) / (maxDb - minDb);
        return specRect.getBottom() - norm * specRect.getHeight();
    };

    // Vertical dB grid (-12 .. -72 dB: centers real -14 LUFS / -24 dB RMS mixes right across 50% vertical height!)
    g.setFont(makeMonoFont(8.2f));
    for (int db : { -12, -24, -36, -48, -60, -72 })
    {
        const float y = dbToY(static_cast<float>(db));
        g.setColour(db == -24 ? kGold.withAlpha(0.28f) : kCardBorder.withAlpha(0.38f));
        g.drawHorizontalLine(juce::roundToInt(y), specRect.getX(), specRect.getRight());
        g.setColour(kTextDim);
        g.drawText(juce::String(db), juce::roundToInt(area.getX()), juce::roundToInt(y - 5.0f),
                   static_cast<int>(padL - 4.0f), 10, juce::Justification::centredRight);
    }

    // 6 Acoustic Mix Zones across top of plot with live band averages
    struct BandZone { const char* name; double fLo; double fHi; };
    static constexpr std::array<BandZone, 6> kZones {{
        { "SUB",      20.0,    60.0 },
        { "BASS",     60.0,   250.0 },
        { "LOW-MID", 250.0,   800.0 },
        { "MID",     800.0,  2500.0 },
        { "PRESENCE",2500.0, 8000.0 },
        { "AIR",     8000.0,20000.0 }
    }};

    for (size_t z = 0; z < kZones.size(); ++z)
    {
        const float x0 = specRect.getX() + freqToNormX(kZones[z].fLo) * specRect.getWidth();
        const float x1 = specRect.getX() + freqToNormX(kZones[z].fHi) * specRect.getWidth();
        if (z > 0)
        {
            g.setColour(kGold.withAlpha(0.16f));
            g.drawVerticalLine(juce::roundToInt(x0), specRect.getY(), specRect.getBottom());
        }

        const int b0 = std::clamp(static_cast<int>(std::lround(NRass::freqHzToBinFloat(kZones[z].fLo))), 0, NRass::kNumFreqBins - 1);
        const int b1 = std::clamp(static_cast<int>(std::lround(NRass::freqHzToBinFloat(kZones[z].fHi))), b0, NRass::kNumFreqBins - 1);
        double bandAcc = 0.0;
        for (int b = b0; b <= b1; ++b)
            bandAcc += static_cast<double>(latest.mixTotalDb[static_cast<size_t>(b)]);
        const float bandAvg = static_cast<float>(bandAcc / static_cast<double>(std::max(1, b1 - b0 + 1)));

        g.setFont(makeUiFont(8.2f, true));
        g.setColour(kTextMuted.withAlpha(0.85f));
        g.drawText(kZones[z].name, juce::roundToInt(x0 + 4.0f), juce::roundToInt(specRect.getY() + 3.0f),
                   juce::roundToInt(x1 - x0 - 8.0f), 11, juce::Justification::centred);
        if (bandAvg > -77.0f)
        {
            g.setFont(makeMonoFont(7.8f));
            g.setColour(kGold.withAlpha(0.75f));
            g.drawText(juce::String(bandAvg, 1) + " dB", juce::roundToInt(x0 + 4.0f), juce::roundToInt(specRect.getY() + 13.0f),
                       juce::roundToInt(x1 - x0 - 8.0f), 10, juce::Justification::centred);
        }
    }

    // Compute 1 kHz reference anchor level for subtle Tonal Balance target corridor
    const float tiltParam = nbundle::dsp::loadFloat(processor.getState(), NRass::params::kRtaTilt, 4.5f);
    double midSum = 0.0;
    int midCnt = 0;
    for (int i = 192; i <= 320; ++i) // ~320 Hz .. 2.0 kHz
    {
        if (latest.mixTotalDb[static_cast<size_t>(i)] > -82.0f)
        {
            midSum += static_cast<double>(latest.mixTotalDb[static_cast<size_t>(i)]);
            ++midCnt;
        }
    }
    const float anchor1kDb = (midCnt > 12) ? static_cast<float>(midSum / static_cast<double>(midCnt)) : -42.0f;

    {
        juce::Graphics::ScopedSaveState clipSpec(g);
        g.reduceClipRegion(specRect.toNearestInt());

        // 1) Shaded Studio Master Tonal Balance Target Corridor (horizontal at +4.5 dB/oct mastering tilt)
        juce::Path corrUpper, corrBand;
        std::vector<juce::Point<float>> lowerPts;
        lowerPts.reserve(80);
        for (int s = 0; s <= 64; ++s)
        {
            const float nx = static_cast<float>(s) / 64.0f;
            const double hz = normXToFreq(nx);
            const float x = specRect.getX() + nx * specRect.getWidth();
            const double octFrom1k = std::log2(hz / 1000.0);

            // Natural mastered mix PSD slope is ~ -4.35 dB/oct; at TILT = +4.5 dB/oct it sits level across 50 Hz .. 12 kHz
            float contour = anchor1kDb + static_cast<float>((-4.35 + static_cast<double>(tiltParam)) * octFrom1k);
            contour += 2.0f * static_cast<float>(std::exp(-std::pow(std::log10(hz / 75.0) / 0.36, 2.0)));
            if (hz < 36.0)
                contour -= static_cast<float>(6.0 * std::pow(std::log2(36.0 / hz), 1.35));
            if (hz > 11000.0)
                contour -= static_cast<float>(4.0 * std::pow(std::log2(hz / 11000.0), 1.25));

            const float yHi = dbToY(contour + 4.5f);
            const float yLo = dbToY(contour - 4.5f);
            if (s == 0)
            {
                corrBand.startNewSubPath(x, yHi);
                corrUpper.startNewSubPath(x, yHi);
            }
            else
            {
                corrBand.lineTo(x, yHi);
                corrUpper.lineTo(x, yHi);
            }
            lowerPts.emplace_back(x, yLo);
        }
        for (auto it = lowerPts.rbegin(); it != lowerPts.rend(); ++it)
            corrBand.lineTo(*it);
        corrBand.closeSubPath();

        g.setColour(kEmerald.withAlpha(0.065f));
        g.fillPath(corrBand);
        g.setColour(kEmerald.withAlpha(0.18f));
        g.strokePath(corrUpper, juce::PathStrokeType(0.8f));

        // 2) Stored Reference Mix Traces (T1..T4) at full 481-point resolution
        for (int t = 0; t < NRass::kMaxTraces; ++t)
        {
            const auto& tr = processor.getTrace(t);
            if (!tr.active || !tr.visible)
                continue;
            juce::Path tp;
            bool open = false;
            for (int i = 0; i < NRass::kNumFreqBins; ++i)
            {
                const float x = specRect.getX() + binNormX[static_cast<size_t>(i)] * specRect.getWidth();
                if (x > specRect.getRight() + 0.5f) break;
                const float y = dbToY(tr.rtaDb[static_cast<size_t>(i)]);
                if (!open) { tp.startNewSubPath(x, y); open = true; }
                else tp.lineTo(x, y);
            }
            g.setColour(traceColour(t).withAlpha(0.68f));
            g.strokePath(tp, juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // 3) Full-Resolution 481-Point (1/48-Octave) High-Definition Mastering Curves (NO bin skipping!)
        juce::Path mixFill, mixLine, midLine, sideLine, peakLine;
        bool started = false;
        float lastX = specRect.getX();

        for (int i = 0; i < NRass::kNumFreqBins; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            const float x = specRect.getX() + binNormX[si] * specRect.getWidth();
            if (x > specRect.getRight() + 0.5f)
                break;

            const float yTot  = dbToY(latest.mixTotalDb[si]);
            const float yMid  = dbToY(latest.mixMidDb[si]);
            const float ySide = dbToY(latest.mixSideDb[si]);
            const float yPeak = dbToY(latest.mixPeakDb[si]);

            if (!started)
            {
                mixFill.startNewSubPath(x, specRect.getBottom());
                mixFill.lineTo(x, yTot);
                mixLine.startNewSubPath(x, yTot);
                midLine.startNewSubPath(x, yMid);
                sideLine.startNewSubPath(x, ySide);
                peakLine.startNewSubPath(x, yPeak);
                started = true;
            }
            else
            {
                mixFill.lineTo(x, yTot);
                mixLine.lineTo(x, yTot);
                midLine.lineTo(x, yMid);
                sideLine.lineTo(x, ySide);
                peakLine.lineTo(x, yPeak);
            }
            lastX = x;
        }
        if (started)
        {
            mixFill.lineTo(lastX, specRect.getBottom());
            mixFill.closeSubPath();
        }

        g.setGradientFill(juce::ColourGradient(kGold.withAlpha(0.22f), specRect.getX(), specRect.getY() + 24.0f,
                                               kGold.withAlpha(0.015f), specRect.getX(), specRect.getBottom(), false));
        g.fillPath(mixFill);

        g.setColour(kSky.withAlpha(0.46f));
        g.strokePath(sideLine, juce::PathStrokeType(1.05f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setColour(kEmerald.withAlpha(0.50f));
        g.strokePath(midLine, juce::PathStrokeType(1.05f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setColour(kGoldBright.withAlpha(0.32f));
        g.strokePath(peakLine, juce::PathStrokeType(0.95f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Crisp 1.55px high-definition main trace with subtle 0.12 micro-bloom (sharp micro-harmonics, zero blur!)
        drawGlowingPath(g, mixLine, kGoldBright, 1.55f, 0.12f);
    }

    // Bottom Per-Frequency Stereo Phase Correlation Ribbon (-1 .. +1 across 20 Hz .. 20 kHz)
    {
        const float midY = corrRect.getCentreY();
        g.setColour(kCardBorder.withAlpha(0.55f));
        g.drawHorizontalLine(juce::roundToInt(midY), corrRect.getX(), corrRect.getRight());

        g.setFont(makeMonoFont(7.8f));
        g.setColour(kEmerald.withAlpha(0.8f));
        g.drawText("+1", juce::roundToInt(area.getX()), juce::roundToInt(corrRect.getY() + 1.0f), static_cast<int>(padL - 4.0f), 10, juce::Justification::centredRight);
        g.setColour(kTextDim);
        g.drawText("0",  juce::roundToInt(area.getX()), juce::roundToInt(midY - 5.0f), static_cast<int>(padL - 4.0f), 10, juce::Justification::centredRight);
        g.setColour(kCoral.withAlpha(0.8f));
        g.drawText("-1", juce::roundToInt(area.getX()), juce::roundToInt(corrRect.getBottom() - 11.0f), static_cast<int>(padL - 4.0f), 10, juce::Justification::centredRight);

        juce::Graphics::ScopedSaveState clipCorr(g);
        g.reduceClipRegion(corrRect.toNearestInt());

        juce::Path posFill, negFill, corrLine;
        bool started = false;
        float lastX = corrRect.getX();
        const float halfH = corrRect.getHeight() * 0.43f;

        for (int i = 0; i < NRass::kNumFreqBins; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            const float x = corrRect.getX() + binNormX[si] * corrRect.getWidth();
            if (x > corrRect.getRight() + 0.5f)
                break;
            const float c = std::clamp(latest.mixStereoCorr[si], -1.0f, 1.0f);
            const float yPos = midY - std::max(0.0f, c) * halfH;
            const float yNeg = midY - std::min(0.0f, c) * halfH;
            const float y    = midY - c * halfH;

            if (!started)
            {
                posFill.startNewSubPath(x, midY); posFill.lineTo(x, yPos);
                negFill.startNewSubPath(x, midY); negFill.lineTo(x, yNeg);
                corrLine.startNewSubPath(x, y);
                started = true;
            }
            else
            {
                posFill.lineTo(x, yPos);
                negFill.lineTo(x, yNeg);
                corrLine.lineTo(x, y);
            }
            lastX = x;
        }
        if (started)
        {
            posFill.lineTo(lastX, midY); posFill.closeSubPath();
            negFill.lineTo(lastX, midY); negFill.closeSubPath();
        }

        g.setColour(kEmerald.withAlpha(0.24f));
        g.fillPath(posFill);
        g.setColour(kRedAlert.withAlpha(0.32f));
        g.fillPath(negFill);
        g.setColour(kEmerald.brighter(0.1f).withAlpha(0.85f));
        g.strokePath(corrLine, juce::PathStrokeType(1.35f));
    }

    g.setColour(kCardBorder);
    g.drawRoundedRectangle(specRect, 4.0f, 0.9f);
    g.drawRoundedRectangle(corrRect, 4.0f, 0.9f);

    // Bottom-left Legend Strip inside Spectrum Plot
    const int legY = juce::roundToInt(specRect.getBottom() - 15.0f);
    g.setFont(makeUiFont(8.5f, true));
    g.setColour(kGold);
    g.drawText("STEREO MIX (L+R)", juce::roundToInt(specRect.getX() + 8.0f), legY, 102, 12, juce::Justification::centredLeft);
    g.setColour(kEmerald);
    g.drawText("MID", juce::roundToInt(specRect.getX() + 114.0f), legY, 30, 12, juce::Justification::centredLeft);
    g.setColour(kSky);
    g.drawText("SIDE", juce::roundToInt(specRect.getX() + 146.0f), legY, 34, 12, juce::Justification::centredLeft);
    g.setColour(kGoldBright.withAlpha(0.8f));
    g.drawText("PEAK MAX", juce::roundToInt(specRect.getX() + 184.0f), legY, 62, 12, juce::Justification::centredLeft);
    g.setColour(kEmerald.withAlpha(0.7f));
    g.drawText("TONAL TARGET", juce::roundToInt(specRect.getX() + 250.0f), legY, 88, 12, juce::Justification::centredLeft);

    g.setColour(kTextMuted);
    g.drawText("STEREO PHASE CORRELATION", juce::roundToInt(corrRect.getX() + 8.0f), juce::roundToInt(corrRect.getY() + 3.0f), 165, 11, juce::Justification::centredLeft);

    // Interactive Mix Spectrum Crosshair Readout
    if (hoverActive && hoverPos.x >= specRect.getX() && hoverPos.x <= specRect.getRight())
    {
        const float nx = (hoverPos.x - specRect.getX()) / specRect.getWidth();
        const double hz = normXToFreq(nx);
        const float tot  = sampleGridAtFreq(latest.mixTotalDb, hz);
        const float mid  = sampleGridAtFreq(latest.mixMidDb, hz);
        const float side = sampleGridAtFreq(latest.mixSideDb, hz);
        const float corr = sampleGridAtFreq(latest.mixStereoCorr, hz);

        g.setColour(kGoldBright.withAlpha(0.45f));
        g.drawVerticalLine(juce::roundToInt(hoverPos.x), specRect.getY(), corrRect.getBottom());

        const juce::String txt = nbundle::fmtFreq(hz) + " (" + freqToNoteName(hz) + ")  |  MIX "
                               + juce::String(tot, 1) + " dB  |  M " + juce::String(mid, 1)
                               + " / S " + juce::String(side, 1) + "  |  CORR "
                               + (corr >= 0.0f ? "+" : "") + juce::String(corr, 2);

        const int boxW = 344;
        const int boxX = juce::jlimit(juce::roundToInt(specRect.getX() + 6.0f),
                                      juce::roundToInt(specRect.getRight() - boxW - 6.0f),
                                      juce::roundToInt(hoverPos.x - boxW * 0.5f));
        const juce::Rectangle<float> pill(static_cast<float>(boxX), specRect.getY() + 26.0f, static_cast<float>(boxW), 18.0f);
        g.setColour(kCardTop.withAlpha(0.94f));
        g.fillRoundedRectangle(pill, 4.0f);
        g.setColour(kGold.withAlpha(0.70f));
        g.drawRoundedRectangle(pill, 4.0f, 0.9f);
        g.setFont(makeMonoFont(9.0f, true));
        g.setColour(kTextMain);
        g.drawText(txt, pill.toNearestInt(), juce::Justification::centred);
    }
}

void RassOledDisplay::paintTransferFunction(juce::Graphics& g, juce::Rectangle<float> area)
{
    using namespace nbundle::theme;
    auto& apvts = processor.getState();
    const int magRangeIdx = nbundle::dsp::loadInt(apvts, NRass::params::kMagRangeDb, 0);
    const float maxDb = (magRangeIdx == 0) ? 18.0f : 36.0f;
    const float cohBlank = nbundle::dsp::loadFloat(apvts, NRass::params::kCohBlankPct, 25.0f) * 0.01f;

    const float padL = 38.0f;
    const float padR = 36.0f;
    const float totalH = area.getHeight();
    const float magH = std::floor(totalH * 0.60f);
    const float gapH = 15.0f;
    const float phH  = totalH - magH - gapH - 13.0f;

    const juce::Rectangle<float> magRect(area.getX() + padL, area.getY() + 2.0f,
                                         area.getWidth() - padL - padR, magH);
    const juce::Rectangle<float> phRect(area.getX() + padL, magRect.getBottom() + gapH,
                                        area.getWidth() - padL - padR, phH);

    // Wells
    g.setColour(kBgObsidian.withAlpha(0.55f));
    g.fillRoundedRectangle(magRect, 4.0f);
    g.fillRoundedRectangle(phRect, 4.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(magRect, 4.0f, 0.9f);
    g.drawRoundedRectangle(phRect, 4.0f, 0.9f);

    drawFreqGrid(g, magRect, true);
    drawFreqGrid(g, phRect, true);

    auto dbToY = [&](float db) noexcept
    {
        const float norm = (std::clamp(db, -maxDb, maxDb) + maxDb) / (2.0f * maxDb);
        return magRect.getBottom() - norm * magRect.getHeight();
    };
    auto cohToY = [&](float c) noexcept
    {
        return magRect.getBottom() - std::clamp(c, 0.0f, 1.0f) * magRect.getHeight();
    };
    auto phToY = [&](float deg) noexcept
    {
        const float norm = (std::clamp(deg, -180.0f, 180.0f) + 180.0f) / 360.0f;
        return phRect.getBottom() - norm * phRect.getHeight();
    };

    // Magnitude horizontal dB grid + right-axis Coherence (%) labels
    g.setFont(makeMonoFont(8.2f));
    const float stepDb = (magRangeIdx == 0) ? 6.0f : 12.0f;
    for (int k = -3; k <= 3; ++k)
    {
        const float db = static_cast<float>(k) * stepDb;
        const float y = dbToY(db);
        g.setColour(k == 0 ? kGold.withAlpha(0.38f) : kCardBorder.withAlpha(0.45f));
        g.drawHorizontalLine(juce::roundToInt(y), magRect.getX(), magRect.getRight());

        g.setColour(k == 0 ? kGold : kTextDim);
        const juce::String lbl = (db > 0.1f ? "+" : "") + juce::String(static_cast<int>(db));
        g.drawText(lbl, juce::roundToInt(area.getX()), juce::roundToInt(y - 5.0f),
                   static_cast<int>(padL - 4.0f), 10, juce::Justification::centredRight);
    }

    for (int pct : { 100, 75, 50, 25 })
    {
        const float y = cohToY(static_cast<float>(pct) * 0.01f);
        g.setColour(kCoral.withAlpha(0.75f));
        g.drawText(juce::String(pct) + "%", juce::roundToInt(magRect.getRight() + 3.0f),
                   juce::roundToInt(y - 5.0f), static_cast<int>(padR - 4.0f), 10, juce::Justification::centredLeft);
    }

    // Phase horizontal grid (-180, -90, 0, +90, +180)
    for (int deg : { -180, -90, 0, 90, 180 })
    {
        const float y = phToY(static_cast<float>(deg));
        g.setColour(deg == 0 ? kSky.withAlpha(0.42f) : kCardBorder.withAlpha(0.42f));
        g.drawHorizontalLine(juce::roundToInt(y), phRect.getX(), phRect.getRight());

        if (deg != -180 && deg != 180)
        {
            g.setColour(deg == 0 ? kSky : kTextDim);
            const juce::String lbl = (deg > 0 ? "+" : "") + juce::String(deg) + juce::String::fromUTF8("\xc2\xb0");
            g.drawText(lbl, juce::roundToInt(area.getX()), juce::roundToInt(y - 5.0f),
                       static_cast<int>(padL - 4.0f), 10, juce::Justification::centredRight);
        }
    }

    // 1) Captured Reference Traces (T1..T4)
    {
        juce::Graphics::ScopedSaveState clipMag(g);
        g.reduceClipRegion(magRect.toNearestInt());
        for (int t = 0; t < NRass::kMaxTraces; ++t)
        {
            const auto& tr = processor.getTrace(t);
            if (!tr.active || !tr.visible)
                continue;
            juce::Path tp;
            bool started = false;
            for (int i = 0; i < NRass::kNumFreqBins; ++i)
            {
                const float x = magRect.getX() + binNormX[static_cast<size_t>(i)] * magRect.getWidth();
                if (x > magRect.getRight())
                    break;
                const float y = dbToY(tr.magDb[static_cast<size_t>(i)]);
                if (!started) { tp.startNewSubPath(x, y); started = true; }
                else tp.lineTo(x, y);
            }
            g.setColour(traceColour(t).withAlpha(0.72f));
            g.strokePath(tp, juce::PathStrokeType(1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    {
        juce::Graphics::ScopedSaveState clipPh(g);
        g.reduceClipRegion(phRect.toNearestInt());
        for (int t = 0; t < NRass::kMaxTraces; ++t)
        {
            const auto& tr = processor.getTrace(t);
            if (!tr.active || !tr.visible)
                continue;
            juce::Path tp;
            bool open = false;
            float prevDeg = 0.0f;
            for (int i = 0; i < NRass::kNumFreqBins; ++i)
            {
                const float x = phRect.getX() + binNormX[static_cast<size_t>(i)] * phRect.getWidth();
                if (x > phRect.getRight())
                    break;
                const float c = tr.coherence[static_cast<size_t>(i)];
                const float deg = tr.phaseDeg[static_cast<size_t>(i)];
                if (c < cohBlank || (open && std::abs(deg - prevDeg) > 150.0f))
                    open = false;
                if (c >= cohBlank)
                {
                    const float y = phToY(deg);
                    if (!open) { tp.startNewSubPath(x, y); open = true; }
                    else tp.lineTo(x, y);
                    prevDeg = deg;
                }
            }
            g.setColour(traceColour(t).withAlpha(0.45f));
            g.strokePath(tp, juce::PathStrokeType(1.1f));
        }
    }

    // 2) Live Coherence Trace (top coral line) + Live Magnitude Curve
    {
        juce::Graphics::ScopedSaveState clipMag(g);
        g.reduceClipRegion(magRect.toNearestInt());

        juce::Path cohPath;
        juce::Path magValidPath;
        juce::Path magDimPath;
        bool cohOpen = false, validOpen = false, dimOpen = false;

        for (int i = 0; i < NRass::kNumFreqBins; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            const float x = magRect.getX() + binNormX[si] * magRect.getWidth();
            if (x > magRect.getRight() + 0.5f)
                break;

            const float c = latest.coherence[si];
            const float cy = cohToY(c);
            if (!cohOpen) { cohPath.startNewSubPath(x, cy); cohOpen = true; }
            else cohPath.lineTo(x, cy);

            const float my = dbToY(latest.tfMagDb[si]);
            if (!dimOpen) { magDimPath.startNewSubPath(x, my); dimOpen = true; }
            else magDimPath.lineTo(x, my);

            if (c >= cohBlank)
            {
                if (!validOpen) { magValidPath.startNewSubPath(x, my); validOpen = true; }
                else magValidPath.lineTo(x, my);
            }
            else
            {
                validOpen = false;
            }
        }

        if (cohBlank > 0.01f)
        {
            g.setColour(kGold.withAlpha(0.20f));
            g.strokePath(magDimPath, juce::PathStrokeType(1.2f));
        }

        g.setColour(kCoral.withAlpha(0.82f));
        g.strokePath(cohPath, juce::PathStrokeType(1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        drawGlowingPath(g, cohBlank > 0.01f ? magValidPath : magDimPath, kGold, 2.0f, 0.24f);
    }

    // 3) Live Phase Curve (wrap-safe + coherence-blanked)
    {
        juce::Graphics::ScopedSaveState clipPh(g);
        g.reduceClipRegion(phRect.toNearestInt());

        juce::Path phValid;
        bool open = false;
        float prevDeg = 0.0f;

        for (int i = 0; i < NRass::kNumFreqBins; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            const float x = phRect.getX() + binNormX[si] * phRect.getWidth();
            if (x > phRect.getRight() + 0.5f)
                break;

            const float c = latest.coherence[si];
            const float deg = latest.tfPhaseDeg[si];
            if (c < cohBlank || (open && std::abs(deg - prevDeg) > 150.0f))
                open = false;

            if (c >= cohBlank)
            {
                const float py = phToY(deg);
                if (!open) { phValid.startNewSubPath(x, py); open = true; }
                else phValid.lineTo(x, py);
                prevDeg = deg;
            }
        }
        drawGlowingPath(g, phValid, kSky, 1.75f, 0.20f);
    }

    // Pane micro-legends (COHERENCE placed bottom-right so it never collides with 95-100% top coherence line)
    g.setFont(makeUiFont(8.8f, true));
    g.setColour(kGold);
    g.drawText("MAGNITUDE H1 (dB)", juce::roundToInt(magRect.getX() + 8.0f), juce::roundToInt(magRect.getY() + 5.0f), 116, 12, juce::Justification::centredLeft);
    g.setColour(kCoral);
    g.drawText("COHERENCE (%)", juce::roundToInt(magRect.getRight() - 94.0f), juce::roundToInt(magRect.getBottom() - 16.0f), 86, 12, juce::Justification::centredRight);
    g.setColour(kSky);
    g.drawText("PHASE (DEG)", juce::roundToInt(phRect.getX() + 8.0f), juce::roundToInt(phRect.getY() + 4.0f), 100, 12, juce::Justification::centredLeft);

    // Active Trace Legend Pills
    int lx = juce::roundToInt(magRect.getX() + 128.0f);
    for (int t = 0; t < NRass::kMaxTraces; ++t)
    {
        const auto& tr = processor.getTrace(t);
        if (!tr.active || !tr.visible)
            continue;
        g.setColour(traceColour(t));
        g.drawText(tr.label, lx, juce::roundToInt(magRect.getY() + 5.0f), 26, 12, juce::Justification::centredLeft);
        lx += 28;
    }

    // Interactive Crosshair Cursor Readout
    if (hoverActive && hoverPos.x >= magRect.getX() && hoverPos.x <= magRect.getRight())
    {
        const float nx = (hoverPos.x - magRect.getX()) / magRect.getWidth();
        const double hz = normXToFreq(nx);
        const float mag = sampleGridAtFreq(latest.tfMagDb, hz);
        const float ph  = sampleGridAtFreq(latest.tfPhaseDeg, hz);
        const float coh = sampleGridAtFreq(latest.coherence, hz) * 100.0f;

        g.setColour(kGoldBright.withAlpha(0.45f));
        g.drawVerticalLine(juce::roundToInt(hoverPos.x), magRect.getY(), magRect.getBottom());
        g.drawVerticalLine(juce::roundToInt(hoverPos.x), phRect.getY(), phRect.getBottom());

        const juce::String txt = nbundle::fmtFreq(hz) + " (" + freqToNoteName(hz) + ")   |   "
                               + nbundle::fmtDb(mag) + "   |   "
                               + (ph >= 0.0f ? "+" : "") + juce::String(ph, 1) + juce::String::fromUTF8("\xc2\xb0")
                               + "   |   COH " + juce::String( juce::roundToInt(coh) ) + "%";

        const int boxW = 292;
        const int boxX = juce::jlimit(juce::roundToInt(magRect.getX() + 6.0f),
                                      juce::roundToInt(magRect.getRight() - boxW - 6.0f),
                                      juce::roundToInt(hoverPos.x - boxW * 0.5f));
        const juce::Rectangle<float> pill(static_cast<float>(boxX), magRect.getY() + 18.0f, static_cast<float>(boxW), 18.0f);
        g.setColour(kCardTop.withAlpha(0.92f));
        g.fillRoundedRectangle(pill, 4.0f);
        g.setColour(kGold.withAlpha(0.70f));
        g.drawRoundedRectangle(pill, 4.0f, 0.9f);
        g.setFont(makeMonoFont(9.2f, true));
        g.setColour(kTextMain);
        g.drawText(txt, pill.toNearestInt(), juce::Justification::centred);
    }
}

void RassOledDisplay::paintRtaAndSpectro(juce::Graphics& g, juce::Rectangle<float> area)
{
    using namespace nbundle::theme;
    const float padL = 38.0f;
    const float padR = 14.0f;
    const float rtaH = std::floor(area.getHeight() * 0.56f);
    const float gapH = 14.0f;
    const float spH  = area.getHeight() - rtaH - gapH - 13.0f;

    const juce::Rectangle<float> rtaRect(area.getX() + padL, area.getY() + 2.0f,
                                         area.getWidth() - padL - padR, rtaH);
    const juce::Rectangle<float> spRect(area.getX() + padL, rtaRect.getBottom() + gapH,
                                        area.getWidth() - padL - padR, spH);

    g.setColour(kBgObsidian.withAlpha(0.55f));
    g.fillRoundedRectangle(rtaRect, 4.0f);
    g.fillRoundedRectangle(spRect, 4.0f);

    drawFreqGrid(g, rtaRect, true);

    constexpr float minDb = -84.0f;
    constexpr float maxDb = 6.0f;
    auto dbToY = [&](float db) noexcept
    {
        const float norm = (std::clamp(db, minDb, maxDb) - minDb) / (maxDb - minDb);
        return rtaRect.getBottom() - norm * rtaRect.getHeight();
    };

    g.setFont(makeMonoFont(8.2f));
    for (int db : { 0, -18, -36, -54, -72 })
    {
        const float y = dbToY(static_cast<float>(db));
        g.setColour(db == 0 ? kGold.withAlpha(0.35f) : kCardBorder.withAlpha(0.42f));
        g.drawHorizontalLine(juce::roundToInt(y), rtaRect.getX(), rtaRect.getRight());
        g.setColour(kTextDim);
        g.drawText(juce::String(db), juce::roundToInt(area.getX()), juce::roundToInt(y - 5.0f),
                   static_cast<int>(padL - 4.0f), 10, juce::Justification::centredRight);
    }

    {
        juce::Graphics::ScopedSaveState clipRta(g);
        g.reduceClipRegion(rtaRect.toNearestInt());

        std::vector<juce::Point<float>> mPts, rPts, pPts;
        mPts.reserve(164); rPts.reserve(164); pPts.reserve(164);

        for (int i = 0; i < NRass::kNumFreqBins; i += 3)
        {
            const size_t si = static_cast<size_t>(i);
            const float x = rtaRect.getX() + binNormX[si] * rtaRect.getWidth();
            if (x > rtaRect.getRight() + 0.5f)
                break;
            mPts.emplace_back(x, dbToY(latest.rtaMeasDb[si]));
            rPts.emplace_back(x, dbToY(latest.rtaRefDb[si]));
            pPts.emplace_back(x, dbToY(latest.rtaPeakDb[si]));
        }

        juce::Path measFill, measLine, refLine, peakLine;
        buildSmoothCurve(mPts, measLine, &measFill, rtaRect.getBottom());
        buildSmoothCurve(rPts, refLine);
        buildSmoothCurve(pPts, peakLine);

        g.setGradientFill(juce::ColourGradient(kGold.withAlpha(0.26f), rtaRect.getX(), rtaRect.getY(),
                                               kGold.withAlpha(0.02f), rtaRect.getX(), rtaRect.getBottom(), false));
        g.fillPath(measFill);

        g.setColour(kSky.withAlpha(0.68f));
        g.strokePath(refLine, juce::PathStrokeType(1.25f));

        g.setColour(kGoldBright.withAlpha(0.45f));
        g.strokePath(peakLine, juce::PathStrokeType(1.0f));

        drawGlowingPath(g, measLine, kGold, 1.9f, 0.22f);
    }

    // Scrolling Spectrograph bitmap
    {
        juce::Graphics::ScopedSaveState clipSp(g);
        g.reduceClipRegion(spRect.reduced(1.0f).toNearestInt());
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImage(spectroImage, spRect.reduced(1.0f), juce::RectanglePlacement::stretchToFit);
    }
    drawFreqGrid(g, spRect, true);

    g.setColour(kCardBorder);
    g.drawRoundedRectangle(rtaRect, 4.0f, 0.9f);
    g.drawRoundedRectangle(spRect, 4.0f, 0.9f);

    g.setFont(makeUiFont(8.8f, true));
    g.setColour(kGold);
    g.drawText("MEAS RTA (dBFS)", juce::roundToInt(rtaRect.getX() + 8.0f), juce::roundToInt(rtaRect.getY() + 4.0f), 110, 12, juce::Justification::centredLeft);
    g.setColour(kSky);
    g.drawText("REF OVERLAY", juce::roundToInt(rtaRect.getX() + 122.0f), juce::roundToInt(rtaRect.getY() + 4.0f), 90, 12, juce::Justification::centredLeft);
    g.setColour(kTextMain.withAlpha(0.85f));
    g.drawText("SPECTROGRAPH WATERFALL", juce::roundToInt(spRect.getX() + 8.0f), juce::roundToInt(spRect.getY() + 4.0f), 160, 12, juce::Justification::centredLeft);

    if (hoverActive && hoverPos.x >= rtaRect.getX() && hoverPos.x <= rtaRect.getRight())
    {
        const float nx = (hoverPos.x - rtaRect.getX()) / rtaRect.getWidth();
        const double hz = normXToFreq(nx);
        const float mDb = sampleGridAtFreq(latest.rtaMeasDb, hz);
        const float pDb = sampleGridAtFreq(latest.rtaPeakDb, hz);

        g.setColour(kGoldBright.withAlpha(0.45f));
        g.drawVerticalLine(juce::roundToInt(hoverPos.x), rtaRect.getY(), spRect.getBottom());

        const juce::String txt = nbundle::fmtFreq(hz) + " (" + freqToNoteName(hz) + ")  |  MEAS "
                               + juce::String(mDb, 1) + " dB  |  PEAK " + juce::String(pDb, 1) + " dB";
        const juce::Rectangle<float> pill(rtaRect.getRight() - 280.0f, rtaRect.getY() + 4.0f, 274.0f, 17.0f);
        g.setColour(kCardTop.withAlpha(0.92f));
        g.fillRoundedRectangle(pill, 4.0f);
        g.setColour(kGold.withAlpha(0.65f));
        g.drawRoundedRectangle(pill, 4.0f, 0.8f);
        g.setFont(makeMonoFont(9.0f, true));
        g.setColour(kTextMain);
        g.drawText(txt, pill.toNearestInt(), juce::Justification::centred);
    }
}

void RassOledDisplay::paintLiveIrAndEtc(juce::Graphics& g, juce::Rectangle<float> area)
{
    using namespace nbundle::theme;
    const float padL = 38.0f;
    const float infoW = 186.0f;
    const juce::Rectangle<float> plotRect(area.getX() + padL, area.getY() + 2.0f,
                                          area.getWidth() - padL - infoW - 16.0f, area.getHeight() - 16.0f);
    const juce::Rectangle<float> infoRect(plotRect.getRight() + 10.0f, area.getY() + 2.0f,
                                          infoW, area.getHeight() - 16.0f);

    g.setColour(kBgObsidian.withAlpha(0.55f));
    g.fillRoundedRectangle(plotRect, 4.0f);
    g.fillRoundedRectangle(infoRect, 4.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(plotRect, 4.0f, 0.9f);
    g.drawRoundedRectangle(infoRect, 4.0f, 0.9f);

    // ETC dB grid (0 .. -60 dB) and Time ms grid (-10 .. +90 ms)
    auto dbToY = [&](float db) noexcept
    {
        const float norm = (std::clamp(db, -60.0f, 0.0f) + 60.0f) / 60.0f;
        return plotRect.getBottom() - norm * plotRect.getHeight();
    };
    auto msToX = [&](float relMs) noexcept
    {
        const float norm = (relMs - latest.irWindowStartMs) / std::max(1.0f, latest.irWindowSpanMs);
        return plotRect.getX() + norm * plotRect.getWidth();
    };

    g.setFont(makeMonoFont(8.2f));
    for (int db : { 0, -12, -24, -36, -48, -60 })
    {
        const float y = dbToY(static_cast<float>(db));
        g.setColour(kCardBorder.withAlpha(0.42f));
        g.drawHorizontalLine(juce::roundToInt(y), plotRect.getX(), plotRect.getRight());
        g.setColour(kTextDim);
        g.drawText(juce::String(db), juce::roundToInt(area.getX()), juce::roundToInt(y - 5.0f),
                   static_cast<int>(padL - 4.0f), 10, juce::Justification::centredRight);
    }

    for (int ms = -10; ms <= 90; ms += 10)
    {
        const float x = msToX(static_cast<float>(ms));
        g.setColour(ms == 0 ? kEmerald.withAlpha(0.65f) : kCardBorder.withAlpha(0.35f));
        g.drawVerticalLine(juce::roundToInt(x), plotRect.getY(), plotRect.getBottom());
        g.setColour(ms == 0 ? kEmerald : kTextDim);
        g.drawText(juce::String(ms) + "ms", juce::roundToInt(x - 18.0f), juce::roundToInt(plotRect.getBottom() + 1.0f),
                   36, 12, juce::Justification::centred);
    }

    {
        juce::Graphics::ScopedSaveState clipIr(g);
        g.reduceClipRegion(plotRect.toNearestInt());

        juce::Path irWavePath, etcPath, schPath;
        const float midY = plotRect.getCentreY();
        const float waveAmp = plotRect.getHeight() * 0.42f;

        for (int i = 0; i < NRass::kIrDisplayPoints; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            const float norm = static_cast<float>(i) / static_cast<float>(NRass::kIrDisplayPoints - 1);
            const float x = plotRect.getX() + norm * plotRect.getWidth();
            const float yWave = midY - latest.irWave[si] * waveAmp;
            const float yEtc  = dbToY(latest.etcDb[si]);
            const float ySch  = dbToY(latest.schroederDb[si]);

            if (i == 0)
            {
                irWavePath.startNewSubPath(x, yWave);
                etcPath.startNewSubPath(x, yEtc);
                schPath.startNewSubPath(x, ySch);
            }
            else
            {
                irWavePath.lineTo(x, yWave);
                etcPath.lineTo(x, yEtc);
                schPath.lineTo(x, ySch);
            }
        }

        g.setColour(kCyan.withAlpha(0.35f));
        g.strokePath(irWavePath, juce::PathStrokeType(1.1f));

        g.setColour(kSky.withAlpha(0.85f));
        g.strokePath(schPath, juce::PathStrokeType(1.6f));

        drawGlowingPath(g, etcPath, kGold, 1.75f, 0.22f);
    }

    g.setFont(makeUiFont(8.8f, true));
    g.setColour(kGold);
    g.drawText("LOG ETC (dB)", juce::roundToInt(plotRect.getRight() - 298.0f), juce::roundToInt(plotRect.getY() + 5.0f), 84, 12, juce::Justification::centredRight);
    g.setColour(kSky);
    g.drawText("SCHROEDER DECAY", juce::roundToInt(plotRect.getRight() - 208.0f), juce::roundToInt(plotRect.getY() + 5.0f), 114, 12, juce::Justification::centredRight);
    g.setColour(kCyan);
    g.drawText("LINEAR h(t)", juce::roundToInt(plotRect.getRight() - 88.0f), juce::roundToInt(plotRect.getY() + 5.0f), 80, 12, juce::Justification::centredRight);

    // Acoustic IR Metrics Sidebar
    auto row = infoRect.reduced(12.0f, 10.0f);
    auto drawStat = [&](const juce::String& label, const juce::String& val, juce::Colour col)
    {
        auto r = row.removeFromTop(48.0f);
        g.setFont(makeUiFont(8.8f, true));
        g.setColour(kTextMuted);
        g.drawText(label, r.removeFromTop(14.0f).toNearestInt(), juce::Justification::centredLeft);
        g.setFont(makeMonoFont(15.0f, true));
        g.setColour(col);
        g.drawText(val, r.removeFromTop(22.0f).toNearestInt(), juce::Justification::centredLeft);
    };

    drawStat("PROPAGATION DELAY",
             latest.delayValid ? fmtSignedMs(latest.detectedDelayMs) : "-- ms",
             latest.delayValid ? kGold : kTextDim);
    drawStat("ACOUSTIC DISTANCE",
             latest.delayValid ? (juce::String(latest.detectedDistanceM, 2) + " m") : "-- m",
             latest.delayValid ? kEmerald : kTextDim);
    drawStat("EARLY DECAY (EDT)",
             latest.edtSec > 0.01f ? (juce::String(latest.edtSec, 2) + " s") : "DRY / <25ms",
             latest.edtSec > 0.01f ? kSky : kTextMuted);
    drawStat("REVERB TIME (RT60)",
             latest.rt60Valid ? (juce::String(latest.rt60Sec, 2) + " s") : "DRY / N/A",
             latest.rt60Valid ? kGoldBright : kTextMuted);
    drawStat("POLARITY",
             latest.delayValid ? (latest.detectedInvert ? "INVERTED (180)" : "NORMAL (+)") : "--",
             latest.detectedInvert ? kCoral : kEmerald);
}

void RassOledDisplay::paintSplAndLeq(juce::Graphics& g, juce::Rectangle<float> area)
{
    using namespace nbundle::theme;
    const float cardH = 74.0f;
    const float gap = 8.0f;
    const float cardW = (area.getWidth() - gap * 4.0f) / 5.0f;

    struct SplTile { const char* title; float val; const char* sub; juce::Colour accent; };
    const juce::Colour leqCol = (latest.splLeqA >= 102.0f) ? kRedAlert : ((latest.splLeqA >= 95.0f) ? kAmber : kGold);
    const std::array<SplTile, 5> tiles {{
        { "FAST dBA",  latest.splFastA, "IEC 61672 A-WT",  kEmerald },
        { "FAST dBC",  latest.splFastC, "IEC 61672 C-WT",  kSky },
        { "LAeq",      latest.splLeqA,  "INTEGRATED A",    leqCol },
        { "LCeq",      latest.splLeqC,  "INTEGRATED C",    kCyan },
        { "PEAK dBC",  latest.splPeakC, "TRUE C-PEAK",     latest.splPeakC >= 115.0f ? kRedAlert : kCoral }
    }};

    for (size_t i = 0; i < tiles.size(); ++i)
    {
        const juce::Rectangle<float> r(area.getX() + static_cast<float>(i) * (cardW + gap), area.getY() + 2.0f, cardW, cardH);
        g.setColour(kBgObsidian.withAlpha(0.65f));
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(tiles[i].accent.withAlpha(0.45f));
        g.drawRoundedRectangle(r, 5.0f, 1.0f);

        g.setFont(makeUiFont(9.0f, true));
        g.setColour(kTextMuted);
        g.drawText(tiles[i].title, r.withHeight(18.0f).reduced(8.0f, 2.0f).toNearestInt(), juce::Justification::centredLeft);

        g.setFont(makeMonoFont(22.0f, true));
        g.setColour(tiles[i].accent);
        g.drawText(juce::String(tiles[i].val, 1) + " dB",
                   juce::Rectangle<float>(r.getX() + 8.0f, r.getY() + 20.0f, r.getWidth() - 16.0f, 30.0f).toNearestInt(),
                   juce::Justification::centredLeft);

        g.setFont(makeMonoFont(8.2f));
        g.setColour(kTextDim);
        g.drawText(tiles[i].sub,
                   juce::Rectangle<float>(r.getX() + 8.0f, r.getBottom() - 17.0f, r.getWidth() - 16.0f, 13.0f).toNearestInt(),
                   juce::Justification::centredLeft);
    }

    // 30-second SPL & LEQ Compliance History Graph
    const float padL = 36.0f;
    const juce::Rectangle<float> histRect(area.getX() + padL, area.getY() + cardH + 12.0f,
                                          area.getWidth() - padL - 6.0f, area.getHeight() - cardH - 24.0f);
    g.setColour(kBgObsidian.withAlpha(0.55f));
    g.fillRoundedRectangle(histRect, 4.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(histRect, 4.0f, 0.9f);

    constexpr float minSpl = 40.0f;
    constexpr float maxSpl = 120.0f;
    auto splToY = [&](float spl) noexcept
    {
        const float norm = (std::clamp(spl, minSpl, maxSpl) - minSpl) / (maxSpl - minSpl);
        return histRect.getBottom() - norm * histRect.getHeight();
    };

    g.setFont(makeMonoFont(8.2f));
    for (int spl : { 120, 100, 80, 60, 40 })
    {
        const float y = splToY(static_cast<float>(spl));
        g.setColour(spl == 100 ? kCoral.withAlpha(0.35f) : kCardBorder.withAlpha(0.38f));
        g.drawHorizontalLine(juce::roundToInt(y), histRect.getX(), histRect.getRight());
        g.setColour(spl == 100 ? kCoral : kTextDim);
        g.drawText(juce::String(spl), juce::roundToInt(area.getX()), juce::roundToInt(y - 5.0f),
                   static_cast<int>(padL - 4.0f), 10, juce::Justification::centredRight);
    }

    {
        juce::Graphics::ScopedSaveState clipH(g);
        g.reduceClipRegion(histRect.toNearestInt());

        juce::Path pathA, pathC, pathLeq;
        for (int i = 0; i < NRass::kSplHistoryPts; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            const float x = histRect.getX() + (static_cast<float>(i) / static_cast<float>(NRass::kSplHistoryPts - 1)) * histRect.getWidth();
            const float yA = splToY(latest.splHistA[si]);
            const float yC = splToY(latest.splHistC[si]);
            const float yL = splToY(latest.splHistLeq[si]);
            if (i == 0)
            {
                pathA.startNewSubPath(x, yA);
                pathC.startNewSubPath(x, yC);
                pathLeq.startNewSubPath(x, yL);
            }
            else
            {
                pathA.lineTo(x, yA);
                pathC.lineTo(x, yC);
                pathLeq.lineTo(x, yL);
            }
        }
        g.setColour(kSky.withAlpha(0.65f));
        g.strokePath(pathC, juce::PathStrokeType(1.3f));
        g.setColour(kEmerald.withAlpha(0.85f));
        g.strokePath(pathA, juce::PathStrokeType(1.5f));
        drawGlowingPath(g, pathLeq, kGold, 2.0f, 0.22f);
    }

    g.setFont(makeUiFont(8.8f, true));
    g.setColour(kTextMuted);
    g.drawText("30s SPL HISTORY:", juce::roundToInt(histRect.getX() + 8.0f), juce::roundToInt(histRect.getY() + 4.0f), 100, 12, juce::Justification::centredLeft);
    g.setColour(kEmerald);
    g.drawText("dBA", juce::roundToInt(histRect.getX() + 112.0f), juce::roundToInt(histRect.getY() + 4.0f), 32, 12, juce::Justification::centredLeft);
    g.setColour(kSky);
    g.drawText("dBC", juce::roundToInt(histRect.getX() + 146.0f), juce::roundToInt(histRect.getY() + 4.0f), 32, 12, juce::Justification::centredLeft);
    g.setColour(kGold);
    g.drawText("LAeq", juce::roundToInt(histRect.getX() + 180.0f), juce::roundToInt(histRect.getY() + 4.0f), 40, 12, juce::Justification::centredLeft);
}

void RassOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();
    drawOledFrame(g, b, kGold, 7.0f);

    auto& apvts = processor.getState();
    const int viewMode  = nbundle::dsp::loadInt(apvts, NRass::params::kViewMode, 0);
    const int routeMode = nbundle::dsp::loadInt(apvts, NRass::params::kRouteMode, 0);
    const int linkBus   = nbundle::dsp::loadInt(apvts, NRass::params::kLinkBus, 0);
    const double sr     = std::max(8000.0, latest.sampleRate);
    const double dlyMs  = static_cast<double>(nbundle::dsp::loadFloat(apvts, NRass::params::kRefDelayMs, 0.0f))
                        + (static_cast<double>(nbundle::dsp::loadFloat(apvts, NRass::params::kFineSamples, 0.0f)) / sr) * 1000.0;

    // Top OLED Status Strip (x = 12..516, y = 6..26)
    juce::String routeTxt = "L=REF / R=MEAS";
    juce::Colour routeCol = kGold;
    if (routeMode == 1)
    {
        routeTxt = latest.extScActive ? "EXT SC = REF (ACTIVE)" : "EXT SC = REF (NO SC)";
        routeCol = latest.extScActive ? kEmerald : kAmber;
    }
    else if (routeMode == 2)
    {
        routeTxt = "LINK TX -> " + juce::String(NRass::params::kLinkBusNames[static_cast<size_t>(std::clamp(linkBus, 0, 3))]);
        routeCol = kSky;
    }
    else if (routeMode == 3)
    {
        const juce::String bName = NRass::params::kLinkBusNames[static_cast<size_t>(std::clamp(linkBus, 0, 3))];
        routeTxt = latest.linkRxActive ? ("LINK RX <- " + bName) : ("LINK RX <- " + bName + " (WAIT)");
        routeCol = latest.linkRxActive ? kEmerald : kAmber;
    }

    if (latest.frozen)
    {
        routeTxt = "[FROZEN] " + routeTxt;
        routeCol = kAmber;
    }

    const float tiltVal = nbundle::dsp::loadFloat(apvts, NRass::params::kRtaTilt, 0.0f);
    const int smoothIdx = std::clamp(nbundle::dsp::loadInt(apvts, NRass::params::kSmoothOct, 1), 0, 4);

    if (viewMode == 4)
    {
        routeTxt = latest.frozen ? "[FROZEN] STEREO MIX M/S" : "STEREO MIX M/S";
        routeCol = latest.frozen ? kAmber : kGold;
    }

    const juce::String statusLine = (viewMode == 4)
        ? (routeTxt + "  |  8192-PT HD (" + NRass::params::kSmoothOctNames[static_cast<size_t>(smoothIdx)] + ")"
                    + "  |  TILT: " + (tiltVal > 0.05f ? "+" : "") + juce::String(tiltVal, 1) + " dB/o"
                    + "  |  " + juce::String(sr * 0.001, 1) + "k")
        : (routeTxt + "  |  REF dT: " + fmtSignedMs(dlyMs)
                    + "  |  COH: " + juce::String(juce::roundToInt(latest.avgCoherence * 100.0f)) + "%"
                    + "  |  MR-FFT " + juce::String(sr * 0.001, 1) + "k");

    g.setFont(makeMonoFont(9.2f, true));
    g.setColour(routeCol);
    g.drawFittedText(statusLine, 12, 7, 456, 18, juce::Justification::centredLeft, 1);

    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawHorizontalLine(30, 8.0f, b.getWidth() - 8.0f);

    const juce::Rectangle<float> contentArea(8.0f, 34.0f, b.getWidth() - 16.0f, b.getHeight() - 40.0f);
    if (viewMode == 4)
        paintMixSpectrum(g, contentArea);
    else if (viewMode == 0)
        paintTransferFunction(g, contentArea);
    else if (viewMode == 1)
        paintRtaAndSpectro(g, contentArea);
    else if (viewMode == 2)
        paintLiveIrAndEtc(g, contentArea);
    else
        paintSplAndLeq(g, contentArea);
}

//==============================================================================
// NRassAudioProcessorEditor
//==============================================================================
NRassAudioProcessorEditor::NRassAudioProcessorEditor(NRassAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header Controls
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    powerBtn.setTooltip("Enable / bypass nRASS analyzer & signal generator");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NRass::params::kPower, powerBtn);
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
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    addAndMakeVisible(slotABtn);

    copyABBtn.setTooltip("Copy active A/B slot to inactive slot");
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); refreshControlStates(); };
    addAndMakeVisible(copyABBtn);

    slotBBtn.getProperties().set("accent", "4ea8e8");
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);

    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(redoBtn);

    findDelayBtn.getProperties().set("accent", "eab354");
    findDelayBtn.getProperties().set("solidOn", true);
    findDelayBtn.setToggleState(true, juce::dontSendNotification);
    findDelayBtn.setTooltip("Delay Finder: automatically locks Reference Delay & Polarity to direct arrival");
    findDelayBtn.onClick = [this]
    {
        processor.applyDelayFinder();
        refreshControlStates();
    };
    addAndMakeVisible(findDelayBtn);

    captureBtn.getProperties().set("accent", "4ea8e8");
    captureBtn.setTooltip("Capture current live Transfer Function & RTA curve into next trace slot (T1..T4)");
    captureBtn.onClick = [this]
    {
        int slot = nextCaptureSlot;
        for (int i = 0; i < NRass::kMaxTraces; ++i)
        {
            if (!processor.getTrace(i).active)
            {
                slot = i;
                break;
            }
        }
        processor.captureTrace(slot);
        nextCaptureSlot = (slot + 1) % NRass::kMaxTraces;
        refreshControlStates();
    };
    addAndMakeVisible(captureBtn);

    freezeBtn.getProperties().set("accent", "f0a038");
    freezeBtn.setTooltip("Freeze live analyzer display");
    freezeBtn.onClick = [this]
    {
        processor.getEngine().setFrozen(freezeBtn.getToggleState());
        refreshControlStates();
    };
    addAndMakeVisible(freezeBtn);

    clearBtn.setTooltip("Reset temporal averages, RTA peak hold, and LEQ integration");
    clearBtn.onClick = [this] { processor.clearAverages(); };
    addAndMakeVisible(clearBtn);

    autoNormBtn.getProperties().set("accent", "42b8d4");
    autoNormBtn.setTooltip("Auto-center broadband Transfer Function gain offset around 0 dB");
    autoNormAtt = std::make_unique<ButtonAttachment>(apvts, NRass::params::kAutoNorm, autoNormBtn);
    addAndMakeVisible(autoNormBtn);

    delayTrackBtn.getProperties().set("accent", "42c288");
    delayTrackBtn.setTooltip("Continuously track propagation delay changes automatically");
    delayTrackAtt = std::make_unique<ButtonAttachment>(apvts, NRass::params::kDelayTrack, delayTrackBtn);
    addAndMakeVisible(delayTrackBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<RassOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    auto initKnob = [this](juce::Slider& s, const juce::String& accentHex, double defVal,
                           bool bipolar, const juce::String& tip)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        s.setTooltip(tip);
        s.onValueChange = [this] { repaint(); };
        addAndMakeVisible(s);
    };

    // Card 1: Input Routing & Delay Finder
    for (int i = 0; i < NRass::params::kRouteModeCount; ++i)
    {
        auto& b = routeBtns[static_cast<size_t>(i)];
        b.setButtonText(NRass::params::kRouteModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kRouteMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    linkBusBtn.getProperties().set("accent", "4ea8e8");
    linkBusBtn.setTooltip("Select inter-instance Pre/Post Link Bus (A..D)");
    linkBusBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NRass::params::kLinkBus, 0);
        nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kLinkBus, static_cast<float>((cur + 1) % 4));
        refreshControlStates();
    };
    addAndMakeVisible(linkBusBtn);

    invertMeasBtn.getProperties().set("accent", "e87b4a");
    invertMeasBtn.setTooltip("Invert Measurement channel polarity (180 deg)");
    invertMeasAtt = std::make_unique<ButtonAttachment>(apvts, NRass::params::kInvertMeas, invertMeasBtn);
    addAndMakeVisible(invertMeasBtn);

    magRangeBtn.getProperties().set("accent", "eab354");
    magRangeBtn.setTooltip("Toggle Transfer Function vertical scale (+/-18 dB or +/-36 dB)");
    magRangeBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NRass::params::kMagRangeDb, 0);
        nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kMagRangeDb, static_cast<float>(1 - cur));
        refreshControlStates();
    };
    addAndMakeVisible(magRangeBtn);

    zeroDelayBtn.setTooltip("Reset Reference Delay & Fine Samples to 0.00 ms");
    zeroDelayBtn.onClick = [this]
    {
        processor.getUndoManager().beginNewTransaction("Zero Ref Delay");
        nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kRefDelayMs, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kFineSamples, 0.0f);
        refreshControlStates();
    };
    addAndMakeVisible(zeroDelayBtn);

    initKnob(refDelaySlider,    "eab354", 0.0, true,  "Reference Delay (-50..+200 ms, right-click to type)");
    initKnob(fineSamplesSlider, "4ea8e8", 0.0, true,  "Sub-sample Fine Delay trim (-50..+50 samples)");
    refDelaySlider.getProperties().set("unit", "ms");

    refDelayAtt    = std::make_unique<SliderAttachment>(apvts, NRass::params::kRefDelayMs, refDelaySlider);
    fineSamplesAtt = std::make_unique<SliderAttachment>(apvts, NRass::params::kFineSamples, fineSamplesSlider);

    // Card 2: Multi-Res FFT, Averaging & Traces
    for (int i = 0; i < NRass::params::kSmoothOctCount; ++i)
    {
        auto& b = smoothBtns[static_cast<size_t>(i)];
        b.setButtonText(NRass::params::kSmoothOctNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "4ea8e8");
        b.setTooltip("Fractional-octave spectral resolution");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kSmoothOct, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    avgModeBtn.getProperties().set("accent", "42b8d4");
    avgModeBtn.setTooltip("Toggle Complex (Vector) vs Polar (Magnitude) spectral averaging");
    avgModeBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NRass::params::kAvgMode, 0);
        nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kAvgMode, static_cast<float>(1 - cur));
        refreshControlStates();
    };
    addAndMakeVisible(avgModeBtn);

    cohWeightBtn.getProperties().set("accent", "e87b4a");
    cohWeightBtn.setTooltip("Coherence Weighting: weights high-coherence frames more strongly in Polar average");
    cohWeightAtt = std::make_unique<ButtonAttachment>(apvts, NRass::params::kCohWeight, cohWeightBtn);
    addAndMakeVisible(cohWeightBtn);

    for (int t = 0; t < NRass::kMaxTraces; ++t)
    {
        auto& b = traceBtns[static_cast<size_t>(t)];
        b.setButtonText("T" + juce::String(t + 1));
        b.getProperties().set("accent", kTraceHex[static_cast<size_t>(t)]);
        b.setTooltip("Click to capture or toggle trace T" + juce::String(t + 1));
        b.onClick = [this, t]
        {
            processor.toggleTraceVisible(t);
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    clrTracesBtn.setTooltip("Clear all captured reference traces (T1..T4)");
    clrTracesBtn.onClick = [this]
    {
        processor.clearAllTraces();
        nextCaptureSlot = 0;
        refreshControlStates();
    };
    addAndMakeVisible(clrTracesBtn);

    initKnob(avgTimeSlider,  "4ea8e8", 1.5,  false, "Temporal averaging time constant (0.15..16.0 s)");
    initKnob(cohBlankSlider, "e87b4a", 25.0, false, "Coherence blanking threshold (hides noisy bins below %)");
    initKnob(rtaTiltSlider,  "eab354", 4.5,  false, "Visual spectrum tilt (-3.0..+6.0 dB/oct; +4.5 = mastering flat in MIX SPECTRUM, 0.0 = flat pink RTA)");

    avgTimeAtt  = std::make_unique<SliderAttachment>(apvts, NRass::params::kAvgTimeSec, avgTimeSlider);
    cohBlankAtt = std::make_unique<SliderAttachment>(apvts, NRass::params::kCohBlankPct, cohBlankSlider);
    rtaTiltAtt  = std::make_unique<SliderAttachment>(apvts, NRass::params::kRtaTilt, rtaTiltSlider);

    // Card 3: Signal Generator & SPL Cal
    for (int i = 0; i < NRass::params::kGenModeCount; ++i)
    {
        auto& b = genBtns[static_cast<size_t>(i)];
        b.setButtonText(NRass::params::kGenModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", i == 0 ? "8b94a5" : "42c288");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kGenMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    genToRefBtn.getProperties().set("accent", "42c288");
    genToRefBtn.setTooltip("Route internal Signal Generator directly to Reference channel as well as audio output");
    genToRefAtt = std::make_unique<ButtonAttachment>(apvts, NRass::params::kGenToRef, genToRefBtn);
    addAndMakeVisible(genToRefBtn);

    for (int i = 0; i < NRass::params::kSplWeightCount; ++i)
    {
        auto& b = splWeightBtns[static_cast<size_t>(i)];
        b.setButtonText(NRass::params::kSplWeightNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "42b8d4");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NRass::params::kSplWeight, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    initKnob(genLevelSlider, "42c288", -18.0, false, "Built-in Signal Generator output level (-48..0 dBFS)");
    initKnob(genFreqSlider,  "4ea8e8", 1000.0, false, "Sine generator frequency (20 Hz..20 kHz)");
    initKnob(splCalSlider,   "eab354", 105.0, false, "Acoustic SPL calibration offset (dB SPL @ 0 dBFS)");

    genLevelAtt = std::make_unique<SliderAttachment>(apvts, NRass::params::kGenLevelDb, genLevelSlider);
    genFreqAtt  = std::make_unique<SliderAttachment>(apvts, NRass::params::kGenFreqHz, genFreqSlider);
    splCalAtt   = std::make_unique<SliderAttachment>(apvts, NRass::params::kSplCalDb, splCalSlider);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nRASS";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& pr = NRass::presets::kFactoryPresets[static_cast<size_t>(i)];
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
        if (presetBrowser) presetBrowser->refresh();
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this]
    {
        updatePresetDisplay();
        refreshControlStates();
    };
    adapter.deletePreset = [this](const nbundle::PresetEntry& e, juce::String& statusOut) -> bool
    {
        if (e.isUser && e.file.existsAsFile() && e.file.deleteFile())
        {
            if (currentUserPresetPath == e.file.getFullPathName())
                currentUserPresetPath.clear();
            statusOut = "Deleted " + e.name;
            return true;
        }
        statusOut = "Cannot delete factory preset";
        return false;
    };
    adapter.renamePreset = [this](const nbundle::PresetEntry& e, const juce::String& newName, juce::String& statusOut) -> bool
    {
        if (!e.isUser || !e.file.existsAsFile())
        {
            statusOut = "Cannot rename factory preset";
            return false;
        }
        const auto clean = juce::File::createLegalFileName(newName.trim());
        if (clean.isEmpty())
            return false;
        const auto dst = e.file.getSiblingFile(clean + ".xml");
        if (e.file.moveFileTo(dst))
        {
            if (currentUserPresetPath == e.file.getFullPathName())
                currentUserPresetPath = dst.getFullPathName();
            statusOut = "Renamed to " + clean;
            return true;
        }
        return false;
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    const float savedScale = nbundle::loadSavedUiScale("nRASS", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseW, kBaseH);
    applyUiScale(scaleIndex, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NRassAudioProcessorEditor::~NRassAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NRassAudioProcessorEditor::getUserPresetDir()
{
    auto dir = nbundle::getCanonicalUserPresetsDir("nRASS");
    dir.createDirectory();
    return dir;
}

void NRassAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    if (persist)
        nbundle::saveUiScale("nRASS", s);
}

void NRassAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>("Save nRASS Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NRassAudioProcessorEditor> safeThis(this);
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

void NRassAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NRassAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();

    const int routeMode = nbundle::dsp::loadInt(apvts, NRass::params::kRouteMode, 0);
    for (int i = 0; i < NRass::params::kRouteModeCount; ++i)
        routeBtns[static_cast<size_t>(i)].setToggleState(i == routeMode, juce::dontSendNotification);

    const int linkBus = std::clamp(nbundle::dsp::loadInt(apvts, NRass::params::kLinkBus, 0), 0, 3);
    linkBusBtn.setButtonText(NRass::params::kLinkBusNames[static_cast<size_t>(linkBus)]);
    linkBusBtn.setToggleState(routeMode >= 2, juce::dontSendNotification);

    const int magRange = nbundle::dsp::loadInt(apvts, NRass::params::kMagRangeDb, 0);
    magRangeBtn.setButtonText(magRange == 0 ? "+/-18 dB" : "+/-36 dB");
    magRangeBtn.setToggleState(magRange == 1, juce::dontSendNotification);

    const int smoothOct = nbundle::dsp::loadInt(apvts, NRass::params::kSmoothOct, 1);
    for (int i = 0; i < NRass::params::kSmoothOctCount; ++i)
        smoothBtns[static_cast<size_t>(i)].setToggleState(i == smoothOct, juce::dontSendNotification);

    const int avgMode = nbundle::dsp::loadInt(apvts, NRass::params::kAvgMode, 0);
    avgModeBtn.setButtonText(avgMode == 0 ? "COMPLEX" : "POLAR");
    avgModeBtn.setToggleState(avgMode == 0, juce::dontSendNotification);

    for (int t = 0; t < NRass::kMaxTraces; ++t)
    {
        const auto& tr = processor.getTrace(t);
        traceBtns[static_cast<size_t>(t)].setToggleState(tr.active && tr.visible, juce::dontSendNotification);
    }

    const int genMode = nbundle::dsp::loadInt(apvts, NRass::params::kGenMode, 0);
    for (int i = 0; i < NRass::params::kGenModeCount; ++i)
        genBtns[static_cast<size_t>(i)].setToggleState(i == genMode && i != 0, juce::dontSendNotification);
    genFreqSlider.setEnabled(genMode == 3);

    const int splWt = nbundle::dsp::loadInt(apvts, NRass::params::kSplWeight, 0);
    for (int i = 0; i < NRass::params::kSplWeightCount; ++i)
        splWeightBtns[static_cast<size_t>(i)].setToggleState(i == splWt, juce::dontSendNotification);

    freezeBtn.setToggleState(processor.getEngine().isFrozen(), juce::dontSendNotification);
    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NRassAudioProcessorEditor::timerCallback()
{
    currentSnap = processor.getEngine().getSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentSnap);
    meterBridge.setLevels(currentSnap.inLDb, currentSnap.inRDb,
                          currentSnap.outLDb, currentSnap.outRDb,
                          0.0f, false);
    refreshControlStates();
    repaint();
}

void NRassAudioProcessorEditor::resized()
{
    // Header Bar (y = 0..48)
    powerBtn.setBounds(126, 11, 24, 26);
    prevPresetBtn.setBounds(153, 11, 19, 26);
    presetDisplay.setBounds(174, 10, 212, 28);
    nextPresetBtn.setBounds(388, 11, 19, 26);
    savePresetBtn.setBounds(410, 11, 36, 26);

    slotABtn.setBounds(450, 11, 19, 26);
    copyABBtn.setBounds(470, 11, 17, 26);
    slotBBtn.setBounds(488, 11, 19, 26);
    undoBtn.setBounds(511, 11, 35, 26);
    redoBtn.setBounds(548, 11, 35, 26);

    findDelayBtn.setBounds(588, 11, 80, 26);
    captureBtn.setBounds(671, 11, 64, 26);
    freezeBtn.setBounds(738, 11, 54, 26);
    clearBtn.setBounds(795, 11, 46, 26);
    autoNormBtn.setBounds(844, 11, 66, 26);
    delayTrackBtn.setBounds(913, 11, 50, 26);
    scaleBtn.setBounds(966, 11, 42, 26);

    // Upper Deck (y = 56..392)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 930, 336);
    meterBridge.setBounds(950, 56, 78, 336);

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size = 50)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    // Card 1: Input Routing & Delay Finder ({ 12, 402, 332, 206 })
    for (int i = 0; i < NRass::params::kRouteModeCount; ++i)
        routeBtns[static_cast<size_t>(i)].setBounds(22 + i * 78, 430, 74, 22);

    linkBusBtn.setBounds(22,  458, 74, 22);
    invertMeasBtn.setBounds(100, 458, 74, 22);
    magRangeBtn.setBounds(178, 458, 74, 22);
    zeroDelayBtn.setBounds(256, 458, 74, 22);

    placeKnob(refDelaySlider,    58,  504, 50);
    placeKnob(fineSamplesSlider, 134, 504, 50);

    // Card 2: Multi-Res FFT, Averaging & Traces ({ 354, 402, 356, 206 })
    for (int i = 0; i < NRass::params::kSmoothOctCount; ++i)
        smoothBtns[static_cast<size_t>(i)].setBounds(364 + i * 68, 430, 64, 22);

    avgModeBtn.setBounds(364, 458, 84, 22);
    cohWeightBtn.setBounds(452, 458, 68, 22);
    for (int t = 0; t < NRass::kMaxTraces; ++t)
        traceBtns[static_cast<size_t>(t)].setBounds(526 + t * 35, 458, 32, 22);
    clrTracesBtn.setBounds(666, 458, 34, 22);

    placeKnob(avgTimeSlider,  418, 504, 50);
    placeKnob(cohBlankSlider, 532, 504, 50);
    placeKnob(rtaTiltSlider,  646, 504, 50);

    // Card 3: Signal Generator & SPL Cal ({ 720, 402, 308, 206 })
    for (int i = 0; i < NRass::params::kGenModeCount; ++i)
        genBtns[static_cast<size_t>(i)].setBounds(730 + i * 58, 430, 54, 22);

    genToRefBtn.setBounds(730, 458, 88, 22);
    for (int i = 0; i < NRass::params::kSplWeightCount; ++i)
        splWeightBtns[static_cast<size_t>(i)].setBounds(824 + i * 65, 458, 62, 22);

    placeKnob(genLevelSlider, 774, 504, 50);
    placeKnob(genFreqSlider,  874, 504, 50);
    placeKnob(splCalSlider,   974, 504, 50);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NRassAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header surface
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 12, 4, 114, 40 }, "nRASS", "ACOUSTIC SUITE");

    // 3 Lower Module Cards
    nbundle::drawCard(g, { 12,  402, 332, 206 }, "INPUT ROUTING & DELAY FINDER",       kGold);
    nbundle::drawCard(g, { 354, 402, 356, 206 }, "MULTI-RES FFT, AVERAGING & TRACES",  kSky);
    nbundle::drawCard(g, { 720, 402, 308, 206 }, "SIGNAL GENERATOR & SPL CAL",         kEmerald);

    // Card 1 Knob Readouts + Live Delay Finder Telemetry Box
    nbundle::drawKnobReadout(g, refDelaySlider,    "REF DELAY", fmtSignedMs(refDelaySlider.getValue()));
    nbundle::drawKnobReadout(g, fineSamplesSlider, "FINE",      fmtSignedSamples(fineSamplesSlider.getValue()));

    {
        const juce::Rectangle<int> dBox(178, 492, 154, 104);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(dBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(dBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        g.setFont(makeUiFont(8.5f, true));
        g.setColour(kTextMuted);
        g.drawText("DELAY FINDER", dBox.getX() + 8, dBox.getY() + 7, dBox.getWidth() - 16, 12, juce::Justification::centredLeft);

        g.setFont(makeMonoFont(13.5f, true));
        g.setColour(currentSnap.delayValid ? kGold : kTextDim);
        g.drawText(currentSnap.delayValid ? fmtSignedMs(currentSnap.detectedDelayMs) : "WAITING...",
                   dBox.getX() + 8, dBox.getY() + 23, dBox.getWidth() - 16, 18, juce::Justification::centredLeft);

        g.setFont(makeMonoFont(9.5f));
        g.setColour(kSky);
        const juce::String distTxt = currentSnap.delayValid
            ? ("DIST: " + juce::String(currentSnap.detectedDistanceM, 2) + " m")
            : "DIST: -- m";
        g.drawText(distTxt, dBox.getX() + 8, dBox.getY() + 45, dBox.getWidth() - 16, 14, juce::Justification::centredLeft);

        g.setFont(makeMonoFont(9.2f, true));
        g.setColour(currentSnap.detectedInvert ? kCoral : kEmerald);
        const juce::String polTxt = currentSnap.delayValid
            ? (currentSnap.detectedInvert ? "POL: INVERT 180" : "POL: NORMAL (+)")
            : "POL: --";
        g.drawText(polTxt, dBox.getX() + 8, dBox.getY() + 63, dBox.getWidth() - 16, 14, juce::Justification::centredLeft);

        g.setFont(makeMonoFont(8.8f));
        g.setColour(kTextMuted);
        g.drawText("ZERO LATENCY (0 smp)", dBox.getX() + 8, dBox.getY() + 81, dBox.getWidth() - 16, 13, juce::Justification::centredLeft);
    }

    // Card 2 Knob Readouts & Footer Well
    nbundle::drawKnobReadout(g, avgTimeSlider,  "AVG TIME",  juce::String(avgTimeSlider.getValue(), 2) + " s");
    nbundle::drawKnobReadout(g, cohBlankSlider, "COH BLANK", nbundle::fmtPct(cohBlankSlider.getValue()));
    nbundle::drawKnobReadout(g, rtaTiltSlider,  "RTA TILT",
                             (rtaTiltSlider.getValue() > 0.05 ? "+" : "") + juce::String(rtaTiltSlider.getValue(), 1) + " dB/o");

    {
        const juce::Rectangle<int> mBox(364, 577, 336, 21);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(mBox.toFloat(), 4.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(mBox.toFloat().reduced(0.5f), 4.0f, 0.8f);
        g.setFont(makeMonoFont(8.6f));
        g.setColour(kTextMuted);
        g.drawText("MR-FFT: 7-OCTAVE MULTIRATE ENGINE (0.7 Hz LF / 21 ms HF)", mBox.reduced(6, 0), juce::Justification::centred);
    }

    // Card 3 Knob Readouts & Live SPL Mini-Bar
    nbundle::drawKnobReadout(g, genLevelSlider, "GEN LVL",  nbundle::fmtDb(genLevelSlider.getValue(), false));
    nbundle::drawKnobReadout(g, genFreqSlider,  "SINE HZ",  nbundle::fmtFreq(genFreqSlider.getValue()));
    nbundle::drawKnobReadout(g, splCalSlider,   "SPL CAL",  juce::String(splCalSlider.getValue(), 1) + " dB");

    {
        const juce::Rectangle<int> sBox(730, 577, 288, 21);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(sBox.toFloat(), 4.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(sBox.toFloat().reduced(0.5f), 4.0f, 0.8f);

        const juce::String splSummary = "SPL: " + juce::String(currentSnap.splFastA, 1) + " dBA  |  "
                                      + juce::String(currentSnap.splFastC, 1) + " dBC  |  LAeq "
                                      + juce::String(currentSnap.splLeqA, 1);
        g.setFont(makeMonoFont(8.6f, true));
        g.setColour(kEmerald);
        g.drawText(splSummary, sBox.reduced(6, 0), juce::Justification::centred);
    }
}

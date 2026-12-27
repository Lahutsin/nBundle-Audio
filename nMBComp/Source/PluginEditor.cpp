#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseW = 1080;
constexpr int kBaseH = 724;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

inline juce::Colour getBandColour(int bandIdx) noexcept
{
    using namespace nbundle::theme;
    switch (bandIdx)
    {
        case 0: return kCoral;
        case 1: return kGold;
        case 2: return kSky;
        default: return kEmerald;
    }
}

inline const char* getBandAccentHex(int bandIdx) noexcept
{
    switch (bandIdx)
    {
        case 0: return "e87b4a";
        case 1: return "eab354";
        case 2: return "4ea8e8";
        default: return "42c288";
    }
}

inline juce::String formatBandRange(int bandIdx, float f1, float f2, float f3)
{
    switch (bandIdx)
    {
        case 0: return "< " + nbundle::fmtFreq(f1);
        case 1: return nbundle::fmtFreq(f1) + " - " + nbundle::fmtFreq(f2);
        case 2: return nbundle::fmtFreq(f2) + " - " + nbundle::fmtFreq(f3);
        default: return "> " + nbundle::fmtFreq(f3);
    }
}
} // namespace

//==============================================================================
// MultibandOledDisplay
//==============================================================================
MultibandOledDisplay::MultibandOledDisplay(NMBCompAudioProcessor& proc)
    : processor(proc)
{
    for (int i = 0; i < kFftSize; ++i)
    {
        hannWindow[static_cast<size_t>(i)] =
            0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi
                                    * static_cast<float>(i) / static_cast<float>(kFftSize - 1)));
    }
    preSpecDb.fill(-72.0f);
    postSpecDb.fill(-72.0f);
    setTooltip("Click a band to select. Drag crossover handles (X1/X2/X3), threshold line, or makeup node.");
}

MultibandOledDisplay::~MultibandOledDisplay()
{
    if (activeDragParam != nullptr)
    {
        activeDragParam->endChangeGesture();
        activeDragParam = nullptr;
    }
}

void MultibandOledDisplay::setSelectedBand(int bandIdx)
{
    const int clamped = std::clamp(bandIdx, 0, NMBComp::params::kNumBands - 1);
    if (selectedBand != clamped)
    {
        selectedBand = clamped;
        repaint();
    }
}

void MultibandOledDisplay::computeSpectrum(const std::array<float, kFftSize>& timeBuf,
                                           std::array<float, kSpecBins>& smoothedDb) noexcept
{
    for (int i = 0; i < kFftSize; ++i)
        fftWork[static_cast<size_t>(i)] = timeBuf[static_cast<size_t>(i)] * hannWindow[static_cast<size_t>(i)];
    std::fill(fftWork.begin() + kFftSize, fftWork.end(), 0.0f);

    fft.performFrequencyOnlyForwardTransform(fftWork.data());

    const double sr = std::max(8000.0, processor.getActiveSampleRate());
    const float invNorm = 2.0f / static_cast<float>(kFftSize * 0.5);
    const int maxBin = kFftSize / 2 - 1;

    constexpr float fMin = 20.0f;
    constexpr float fMax = 20000.0f;
    const float logRatio = std::log(fMax / fMin);

    for (int i = 0; i < kSpecBins; ++i)
    {
        const float frac0 = static_cast<float>(i) / static_cast<float>(kSpecBins - 1);
        const float frac1 = std::min(1.0f, static_cast<float>(i + 1) / static_cast<float>(kSpecBins - 1));
        const float hz0 = fMin * std::exp(logRatio * frac0);
        const float hz1 = fMin * std::exp(logRatio * frac1);

        const int bin0 = std::clamp(static_cast<int>(std::floor(hz0 * kFftSize / sr)), 1, maxBin);
        const int bin1 = std::clamp(static_cast<int>(std::ceil(hz1 * kFftSize / sr)), bin0, maxBin);

        float peakMag = 0.0f;
        for (int b = bin0; b <= bin1; ++b)
            peakMag = std::max(peakMag, fftWork[static_cast<size_t>(b)]);

        const float mag = peakMag * invNorm;
        const float db = std::clamp(20.0f * std::log10(std::max(1.0e-5f, mag)), -72.0f, 6.0f);
        float& sm = smoothedDb[static_cast<size_t>(i)];
        sm += (db > sm ? 0.58f : 0.16f) * (db - sm);
    }
}

void MultibandOledDisplay::updateData(const NMBComp::MeterSnapshot& meters)
{
    latestMeters = meters;
    processor.getDsp().copySpectrumBuffers(preTime, postTime);
    computeSpectrum(preTime, preSpecDb);
    computeSpectrum(postTime, postSpecDb);
    repaint();
}

juce::Rectangle<float> MultibandOledDisplay::getPlotArea() const noexcept
{
    const auto b = getLocalBounds().toFloat();
    return { 40.0f, 30.0f, b.getWidth() - 80.0f, b.getHeight() - 50.0f };
}

float MultibandOledDisplay::freqToX(float hz, juce::Rectangle<float> plot) const noexcept
{
    const float clamped = std::clamp(hz, 20.0f, 20000.0f);
    const float norm = std::log(clamped / 20.0f) / std::log(1000.0f);
    return plot.getX() + norm * plot.getWidth();
}

float MultibandOledDisplay::xToFreq(float x, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return 20.0f * std::pow(1000.0f, norm);
}

float MultibandOledDisplay::gainDbToY(float db, juce::Rectangle<float> plot) const noexcept
{
    // -18..+18 dB mapped across plot height, 0 dB at vertical center
    const float norm = std::clamp((db + 18.0f) / 36.0f, 0.0f, 1.0f);
    return plot.getBottom() - norm * plot.getHeight();
}

float MultibandOledDisplay::yToGainDb(float y, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((plot.getBottom() - y) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);
    return -18.0f + norm * 36.0f;
}

float MultibandOledDisplay::levelDbToY(float db, juce::Rectangle<float> plot) const noexcept
{
    // -60..0 dB for spectrum & thresholds
    const float norm = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
    return plot.getBottom() - norm * plot.getHeight();
}

float MultibandOledDisplay::yToLevelDb(float y, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((plot.getBottom() - y) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);
    return -60.0f + norm * 60.0f;
}

void MultibandOledDisplay::getBandBoundsX(juce::Rectangle<float> plot, std::array<float, 5>& edgesOut) const noexcept
{
    auto& apvts = processor.getState();
    const float f1 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover1, 140.0f);
    const float f2 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover2, 1000.0f);
    const float f3 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover3, 5500.0f);

    edgesOut[0] = plot.getX();
    edgesOut[1] = freqToX(f1, plot);
    edgesOut[2] = freqToX(f2, plot);
    edgesOut[3] = freqToX(f3, plot);
    edgesOut[4] = plot.getRight();
}

MultibandOledDisplay::DragTarget MultibandOledDisplay::hitTestTarget(const juce::MouseEvent& e, int& hitBandOut) const noexcept
{
    const auto plot = getPlotArea();
    hitBandOut = -1;
    if (!plot.expanded(8.0f).contains(e.position))
        return DragTarget::None;

    std::array<float, 5> edges {};
    getBandBoundsX(plot, edges);

    // 1. Check crossover vertical handles first
    const float d1 = std::abs(e.position.x - edges[1]);
    const float d2 = std::abs(e.position.x - edges[2]);
    const float d3 = std::abs(e.position.x - edges[3]);
    const float minD = std::min({ d1, d2, d3 });
    if (minD <= 8.0f)
    {
        if (minD == d1) return DragTarget::Xover1;
        if (minD == d2) return DragTarget::Xover2;
        return DragTarget::Xover3;
    }

    // Determine which band column pointer is in
    for (int b = 0; b < NMBComp::params::kNumBands; ++b)
    {
        if (e.position.x >= edges[static_cast<size_t>(b)] && e.position.x <= edges[static_cast<size_t>(b + 1)])
        {
            hitBandOut = b;
            break;
        }
    }

    if (hitBandOut < 0)
        return DragTarget::None;

    // 2. Check makeup diamond node & threshold line of hit band (prioritize selected band)
    auto& apvts = processor.getState();
    const auto& ids = NMBComp::params::kBandIds[static_cast<size_t>(hitBandOut)];
    const float bx0 = edges[static_cast<size_t>(hitBandOut)];
    const float bx1 = edges[static_cast<size_t>(hitBandOut + 1)];
    const float cx = 0.5f * (bx0 + bx1);

    const float makeupDb = nbundle::dsp::loadFloat(apvts, ids.makeup, 0.0f);
    const float makeupY = gainDbToY(makeupDb, plot);
    if (std::hypot(e.position.x - cx, e.position.y - makeupY) <= 11.0f)
        return DragTarget::BandMakeup;

    const float threshDb = nbundle::dsp::loadFloat(apvts, ids.thresh, -18.0f);
    const float threshY = levelDbToY(threshDb, plot);
    if (std::abs(e.position.y - threshY) <= 8.0f)
        return DragTarget::BandThresh;

    return DragTarget::None;
}

void MultibandOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    int hitBand = -1;
    const auto nextHover = hitTestTarget(e, hitBand);

    if (nextHover == DragTarget::Xover1 || nextHover == DragTarget::Xover2 || nextHover == DragTarget::Xover3)
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    else if (nextHover == DragTarget::BandThresh || nextHover == DragTarget::BandMakeup)
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    else if (hitBand >= 0)
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);

    if (nextHover != hoverTarget)
    {
        hoverTarget = nextHover;
        repaint();
    }
}

void MultibandOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    if (activeDragParam != nullptr)
    {
        activeDragParam->endChangeGesture();
        activeDragParam = nullptr;
    }

    int hitBand = -1;
    dragTarget = hitTestTarget(e, hitBand);
    auto& apvts = processor.getState();

    if (hitBand >= 0 && hitBand != selectedBand
        && dragTarget != DragTarget::Xover1 && dragTarget != DragTarget::Xover2 && dragTarget != DragTarget::Xover3)
    {
        selectedBand = hitBand;
        if (onBandSelected)
            onBandSelected(selectedBand);
        repaint();
    }

    const char* paramId = nullptr;
    if (dragTarget == DragTarget::Xover1) paramId = NMBComp::params::kXover1;
    else if (dragTarget == DragTarget::Xover2) paramId = NMBComp::params::kXover2;
    else if (dragTarget == DragTarget::Xover3) paramId = NMBComp::params::kXover3;
    else if (dragTarget == DragTarget::BandThresh) paramId = NMBComp::params::kBandIds[static_cast<size_t>(selectedBand)].thresh;
    else if (dragTarget == DragTarget::BandMakeup) paramId = NMBComp::params::kBandIds[static_cast<size_t>(selectedBand)].makeup;

    if (paramId != nullptr)
    {
        if (auto* p = apvts.getParameter(paramId))
        {
            p->beginChangeGesture();
            activeDragParam = p;
        }
    }
}

void MultibandOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (activeDragParam == nullptr)
        return;

    const auto plot = getPlotArea();
    auto& apvts = processor.getState();

    if (dragTarget == DragTarget::Xover1)
    {
        const float f2 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover2, 1000.0f);
        const float hz = std::clamp(xToFreq(e.position.x, plot), 40.0f, std::min(500.0f, f2 * 0.78f));
        activeDragParam->setValueNotifyingHost(activeDragParam->convertTo0to1(hz));
    }
    else if (dragTarget == DragTarget::Xover2)
    {
        const float f1 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover1, 140.0f);
        const float f3 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover3, 5500.0f);
        const float hz = std::clamp(xToFreq(e.position.x, plot), std::max(250.0f, f1 * 1.28f), std::min(3500.0f, f3 * 0.78f));
        activeDragParam->setValueNotifyingHost(activeDragParam->convertTo0to1(hz));
    }
    else if (dragTarget == DragTarget::Xover3)
    {
        const float f2 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover2, 1000.0f);
        const float hz = std::clamp(xToFreq(e.position.x, plot), std::max(1500.0f, f2 * 1.28f), 14000.0f);
        activeDragParam->setValueNotifyingHost(activeDragParam->convertTo0to1(hz));
    }
    else if (dragTarget == DragTarget::BandThresh)
    {
        const float db = std::clamp(yToLevelDb(e.position.y, plot), -60.0f, 0.0f);
        activeDragParam->setValueNotifyingHost(activeDragParam->convertTo0to1(db));
    }
    else if (dragTarget == DragTarget::BandMakeup)
    {
        const float db = std::clamp(yToGainDb(e.position.y, plot), -12.0f, 18.0f);
        activeDragParam->setValueNotifyingHost(activeDragParam->convertTo0to1(db));
    }
}

void MultibandOledDisplay::mouseUp(const juce::MouseEvent& e)
{
    if (activeDragParam != nullptr)
    {
        activeDragParam->endChangeGesture();
        activeDragParam = nullptr;
    }
    dragTarget = DragTarget::None;
    int hitBand = -1;
    hoverTarget = hitTestTarget(e, hitBand);
    repaint();
}

void MultibandOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (dragTarget == DragTarget::None && hoverTarget != DragTarget::None)
    {
        hoverTarget = DragTarget::None;
        repaint();
    }
}

void MultibandOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();
    drawOledFrame(g, b, kGold, 7.0f);

    auto& apvts = processor.getState();
    const bool isLin = (nbundle::dsp::loadInt(apvts, NMBComp::params::kPhaseMode, 0) == NMBComp::params::kLinPhase);
    const float f1 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover1, 140.0f);
    const float f2 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover2, 1000.0f);
    const float f3 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover3, 5500.0f);
    const float ottPct = nbundle::dsp::loadFloat(apvts, NMBComp::params::kOtt, 0.0f);
    const bool deltaOn = nbundle::dsp::loadBool(apvts, NMBComp::params::kDelta, false);
    const bool autoGainOn = nbundle::dsp::loadBool(apvts, NMBComp::params::kAutoGain, false);
    const bool extScOn = nbundle::dsp::loadBool(apvts, NMBComp::params::kExtSc, false);

    // Top OLED status badges
    auto drawBadge = [&](float x, const juce::String& txt, juce::Colour col) -> float
    {
        g.setFont(makeUiFont(9.5f, true));
        const float w = static_cast<float>(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), txt) + 14);
        const auto r = juce::Rectangle<float>(x, 6.0f, w, 17.0f);
        g.setColour(col.withAlpha(0.16f));
        g.fillRoundedRectangle(r, 4.0f);
        g.setColour(col.withAlpha(0.65f));
        g.drawRoundedRectangle(r, 4.0f, 0.9f);
        g.setColour(col.brighter(0.20f));
        g.drawText(txt, r, juce::Justification::centred);
        return r.getRight() + 6.0f;
    };

    float bx = 10.0f;
    const juce::String phaseTxt = isLin
        ? ("LINEAR-PHASE 1025-TAP | " + juce::String(latestMeters.latencySamples) + " smp")
        : (latestMeters.latencySamples > 0
               ? ("MIN-PHASE LR4 | " + juce::String(latestMeters.latencySamples) + " smp")
               : "MIN-PHASE LR4 | 0 smp");
    bx = drawBadge(bx, phaseTxt, isLin ? kCyan : kGold);

    if (ottPct > 0.5f)
        bx = drawBadge(bx, "OTT " + juce::String(static_cast<int>(std::round(ottPct))) + "%", kAmber);
    if (autoGainOn)
        bx = drawBadge(bx, "AUTO " + nbundle::fmtDb(latestMeters.autoGainDb, true), kEmerald);
    if (extScOn)
        bx = drawBadge(bx, "EXT SC", kModAccent);
    if (deltaOn)
        bx = drawBadge(bx, "DELTA AUDITION", kCoral);

    // Selected band indicator on top-right
    {
        const auto col = getBandColour(selectedBand);
        const juce::String selTxt = juce::String("BAND ") + juce::String(selectedBand + 1)
            + " " + NMBComp::params::kBandShortNames[static_cast<size_t>(selectedBand)]
            + " | " + formatBandRange(selectedBand, f1, f2, f3);
        g.setFont(makeMonoFont(9.5f, true));
        const float w = static_cast<float>(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), selTxt) + 14);
        const auto r = juce::Rectangle<float>(b.getRight() - w - 10.0f, 6.0f, w, 17.0f);
        g.setColour(col.withAlpha(0.16f));
        g.fillRoundedRectangle(r, 4.0f);
        g.setColour(col.withAlpha(0.65f));
        g.drawRoundedRectangle(r, 4.0f, 0.9f);
        g.setColour(col.brighter(0.22f));
        g.drawText(selTxt, r, juce::Justification::centred);
    }

    const auto plot = getPlotArea();
    std::array<float, 5> edges {};
    getBandBoundsX(plot, edges);

    // 4 Color-coded band regions + live per-band GR / Upward-boost bars
    const float zeroGainY = gainDbToY(0.0f, plot);

    for (int i = 0; i < NMBComp::params::kNumBands; ++i)
    {
        const auto col = getBandColour(i);
        const bool isSel = (i == selectedBand);
        const bool isByp = nbundle::dsp::loadBool(apvts, NMBComp::params::kBandIds[static_cast<size_t>(i)].bypass, false);
        const float x0 = edges[static_cast<size_t>(i)];
        const float x1 = edges[static_cast<size_t>(i + 1)];
        const auto bandRect = juce::Rectangle<float>(x0, plot.getY(), std::max(2.0f, x1 - x0), plot.getHeight());

        // Shaded band background
        g.setColour(col.withAlpha(isByp ? 0.015f : (isSel ? 0.085f : 0.030f)));
        g.fillRect(bandRect);

        // Selected band top rail highlight
        if (isSel)
        {
            g.setColour(col.withAlpha(0.85f));
            g.fillRect(x0 + 1.0f, plot.getY(), std::max(1.0f, x1 - x0 - 2.0f), 2.5f);
        }

        // Live animated GR (downward) or Upward-Boost (upward) bar anchored to 0 dB center line
        const float dynDb = latestMeters.bandDynGainDb[static_cast<size_t>(i)];
        if (!isByp && std::abs(dynDb) > 0.08f)
        {
            const float dynY = gainDbToY(dynDb, plot);
            const float topY = std::min(zeroGainY, dynY);
            const float barH = std::abs(dynY - zeroGainY);
            const auto barCol = (dynDb < 0.0f) ? col.interpolatedWith(kAmber, 0.35f) : kEmerald;

            g.setGradientFill(juce::ColourGradient(barCol.withAlpha(dynDb < 0.0f ? 0.32f : 0.08f), x0, topY,
                                                   barCol.withAlpha(dynDb < 0.0f ? 0.08f : 0.34f), x0, topY + barH, false));
            g.fillRect(x0 + 2.0f, topY, std::max(1.0f, x1 - x0 - 4.0f), barH);

            g.setColour(barCol.withAlpha(0.85f));
            g.drawHorizontalLine(juce::roundToInt(dynY), x0 + 2.0f, x1 - 2.0f);
        }
    }

    // Subtle Grid lines
    g.setFont(makeMonoFont(8.2f));
    for (float db : { 12.0f, 6.0f, 0.0f, -6.0f, -12.0f })
    {
        const float y = gainDbToY(db, plot);
        g.setColour(db == 0.0f ? kBorderLight.withAlpha(0.75f) : kCardBorder.withAlpha(0.45f));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
        g.setColour(db == 0.0f ? kTextMain.withAlpha(0.7f) : kTextDim);
        const juce::String lbl = (db > 0.0f ? "+" : "") + juce::String(static_cast<int>(db));
        g.drawText(lbl, 4, juce::roundToInt(y - 5.0f), 32, 11, juce::Justification::centredRight);
    }

    // Right Y-axis: spectrum/threshold dB scale
    for (float db : { -6.0f, -18.0f, -30.0f, -42.0f, -54.0f })
    {
        const float y = levelDbToY(db, plot);
        g.setColour(kTextDim.withAlpha(0.75f));
        g.drawText(juce::String(static_cast<int>(db)),
                   juce::roundToInt(plot.getRight() + 4.0f), juce::roundToInt(y - 5.0f),
                   32, 11, juce::Justification::centredLeft);
    }

    // Vertical log-frequency grid lines & labels
    constexpr std::array<float, 10> kGridFreqs { 30.0f, 60.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 18000.0f };
    for (float hz : kGridFreqs)
    {
        const float x = freqToX(hz, plot);
        g.setColour(kCardBorder.withAlpha(0.42f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());

        const juce::String fLbl = (hz >= 1000.0f)
            ? (juce::String(static_cast<int>(hz / 1000.0f)) + "k")
            : juce::String(static_cast<int>(hz));
        g.setColour(kTextDim);
        g.drawText(fLbl, juce::roundToInt(x - 16.0f), juce::roundToInt(plot.getBottom() + 3.0f),
                   32, 13, juce::Justification::centred);
    }

    // Pre & Post 2048-pt FFT Spectrum Curves (clipped cleanly to plot)
    {
        juce::Graphics::ScopedSaveState clipState(g);
        g.reduceClipRegion(plot.toNearestInt());

        juce::Path preFill, preStroke, postStroke;
        const float dx = plot.getWidth() / static_cast<float>(kSpecBins - 1);
        preFill.startNewSubPath(plot.getX(), plot.getBottom());

        for (int i = 0; i < kSpecBins; ++i)
        {
            const float x = plot.getX() + static_cast<float>(i) * dx;
            const float yPre = levelDbToY(preSpecDb[static_cast<size_t>(i)], plot);
            const float yPost = levelDbToY(postSpecDb[static_cast<size_t>(i)], plot);

            preFill.lineTo(x, yPre);
            if (i == 0)
            {
                preStroke.startNewSubPath(x, yPre);
                postStroke.startNewSubPath(x, yPost);
            }
            else
            {
                preStroke.lineTo(x, yPre);
                postStroke.lineTo(x, yPost);
            }
        }
        preFill.lineTo(plot.getRight(), plot.getBottom());
        preFill.closeSubPath();

        g.setColour(kTextMuted.withAlpha(0.11f));
        g.fillPath(preFill);
        g.setColour(kTextMuted.withAlpha(0.32f));
        g.strokePath(preStroke, juce::PathStrokeType(1.0f));

        g.setColour(kTextMain.withAlpha(0.68f));
        g.strokePath(postStroke, juce::PathStrokeType(1.25f));

        // Dynamic Multiband Response Curve (drawGlowingPath)
        // Smooth LR4-like power weighting across the 4 bands
        std::array<float, 4> bandGains {};
        for (int i = 0; i < 4; ++i)
        {
            const bool byp = nbundle::dsp::loadBool(apvts, NMBComp::params::kBandIds[static_cast<size_t>(i)].bypass, false);
            bandGains[static_cast<size_t>(i)] = byp ? 0.0f : latestMeters.bandTotalGainDb[static_cast<size_t>(i)];
        }

        juce::Path respCurve;
        constexpr int kCurvePts = 180;
        for (int i = 0; i < kCurvePts; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const float x = plot.getX() + norm * plot.getWidth();
            const float hz = xToFreq(x, plot);

            // Smooth 4th-order LR power crossover weights
            auto lpW = [](float f, float fc) noexcept
            {
                const float r = f / std::max(1.0f, fc);
                const float r4 = r * r * r * r;
                return 1.0f / (1.0f + r4);
            };
            const float wLow = lpW(hz, f1);
            const float w12  = lpW(hz, f2);
            const float w123 = lpW(hz, f3);

            const float w0 = wLow * w12;
            const float w1 = (1.0f - wLow) * w12;
            const float w2 = (1.0f - w12) * w123;
            const float w3 = (1.0f - w12) * (1.0f - w123);
            const float sumW = std::max(1.0e-6f, w0 + w1 + w2 + w3);

            const float compositeDb = (w0 * bandGains[0] + w1 * bandGains[1] + w2 * bandGains[2] + w3 * bandGains[3]) / sumW;
            const float cy = gainDbToY(compositeDb, plot);

            if (i == 0)
                respCurve.startNewSubPath(x, cy);
            else
                respCurve.lineTo(x, cy);
        }

        drawGlowingPath(g, respCurve, kGoldBright, 2.0f, 0.24f);
    }

    // Per-band draggable Threshold lines & Makeup gain nodes
    for (int i = 0; i < NMBComp::params::kNumBands; ++i)
    {
        const auto col = getBandColour(i);
        const bool isSel = (i == selectedBand);
        const auto& ids = NMBComp::params::kBandIds[static_cast<size_t>(i)];
        const float x0 = edges[static_cast<size_t>(i)] + 2.0f;
        const float x1 = edges[static_cast<size_t>(i + 1)] - 2.0f;
        if (x1 <= x0 + 4.0f)
            continue;

        // Threshold dashed line
        const float threshDb = nbundle::dsp::loadFloat(apvts, ids.thresh, -18.0f);
        const float ty = levelDbToY(threshDb, plot);
        const float dashes[2] { 4.0f, 3.0f };
        juce::Path thLine, thDashed;
        thLine.startNewSubPath(x0, ty);
        thLine.lineTo(x1, ty);
        juce::PathStrokeType(isSel ? 1.5f : 1.0f).createDashedStroke(thDashed, thLine, dashes, 2);
        const bool thHot = isSel && (hoverTarget == DragTarget::BandThresh || dragTarget == DragTarget::BandThresh);
        g.setColour(col.withAlpha(thHot ? 1.0f : (isSel ? 0.78f : 0.28f)));
        g.fillPath(thDashed);

        if (isSel)
        {
            const juce::String thTxt = "TH " + juce::String(threshDb, 1);
            g.setFont(makeMonoFont(8.5f, true));
            const float tw = static_cast<float>(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), thTxt) + 8);
            const auto thPill = juce::Rectangle<float>(std::min(x1 - tw - 2.0f, x0 + 4.0f),
                                                       std::clamp(ty - 15.0f, plot.getY() + 2.0f, plot.getBottom() - 16.0f),
                                                       tw, 13.0f);
            g.setColour(kBgObsidian.withAlpha(0.86f));
            g.fillRoundedRectangle(thPill, 3.0f);
            g.setColour(col.withAlpha(0.75f));
            g.drawRoundedRectangle(thPill, 3.0f, 0.8f);
            g.setColour(col.brighter(0.25f));
            g.drawText(thTxt, thPill, juce::Justification::centred);
        }

        // Makeup gain diamond node at band center
        const float makeupDb = nbundle::dsp::loadFloat(apvts, ids.makeup, 0.0f);
        const float my = gainDbToY(makeupDb, plot);
        const float cx = 0.5f * (x0 + x1);
        const bool mkHot = isSel && (hoverTarget == DragTarget::BandMakeup || dragTarget == DragTarget::BandMakeup);
        const float r = mkHot ? 6.5f : (isSel ? 5.5f : 3.8f);

        juce::Path diamond;
        diamond.startNewSubPath(cx, my - r);
        diamond.lineTo(cx + r, my);
        diamond.lineTo(cx, my + r);
        diamond.lineTo(cx - r, my);
        diamond.closeSubPath();

        g.setColour(kBgObsidian);
        g.fillPath(diamond);
        g.setColour(col.withAlpha(mkHot ? 1.0f : (isSel ? 0.92f : 0.50f)));
        g.fillPath(diamond);
        g.setColour(mkHot ? juce::Colours::white : kBgObsidian);
        g.strokePath(diamond, juce::PathStrokeType(1.1f));

        if (isSel && (mkHot || std::abs(makeupDb) > 0.05f))
        {
            const juce::String mkTxt = "MK " + nbundle::fmtDb(makeupDb, true);
            g.setFont(makeMonoFont(8.5f, true));
            const float mw = static_cast<float>(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), mkTxt) + 8);
            const auto mkPill = juce::Rectangle<float>(std::clamp(cx - mw * 0.5f, plot.getX() + 2.0f, plot.getRight() - mw - 2.0f),
                                                       std::clamp(my - r - 15.0f, plot.getY() + 2.0f, plot.getBottom() - 16.0f),
                                                       mw, 13.0f);
            g.setColour(kBgObsidian.withAlpha(0.86f));
            g.fillRoundedRectangle(mkPill, 3.0f);
            g.setColour(col.withAlpha(0.75f));
            g.drawRoundedRectangle(mkPill, 3.0f, 0.8f);
            g.setColour(kTextMain);
            g.drawText(mkTxt, mkPill, juce::Justification::centred);
        }
    }

    // 3 Draggable Crossover Handles (X1, X2, X3)
    const std::array<float, 3> xFreqs { f1, f2, f3 };
    const std::array<DragTarget, 3> xTargets { DragTarget::Xover1, DragTarget::Xover2, DragTarget::Xover3 };

    for (int k = 0; k < 3; ++k)
    {
        const float x = edges[static_cast<size_t>(k + 1)];
        const bool hot = (hoverTarget == xTargets[static_cast<size_t>(k)] || dragTarget == xTargets[static_cast<size_t>(k)]);

        g.setColour(hot ? kGoldBright : kBorderLight.brighter(0.25f));
        g.drawLine(x, plot.getY(), x, plot.getBottom(), hot ? 2.0f : 1.2f);

        // Frequency pill tag near top of plot
        const juce::String lbl = nbundle::fmtFreq(xFreqs[static_cast<size_t>(k)]);
        g.setFont(makeMonoFont(8.8f, true));
        const float pw = static_cast<float>(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), lbl) + 10);
        const auto pill = juce::Rectangle<float>(std::clamp(x - pw * 0.5f, plot.getX() + 2.0f, plot.getRight() - pw - 2.0f),
                                                 plot.getY() + 5.0f, pw, 15.0f);
        g.setColour(hot ? kGold : kBgObsidian.withAlpha(0.90f));
        g.fillRoundedRectangle(pill, 3.5f);
        g.setColour(hot ? kGoldBright : kGold.withAlpha(0.65f));
        g.drawRoundedRectangle(pill, 3.5f, 0.9f);
        g.setColour(hot ? kBgObsidian : kGoldBright);
        g.drawText(lbl, pill, juce::Justification::centred);

        // Grip circle at vertical center
        const float gy = plot.getCentreY();
        g.setColour(hot ? kGoldBright : kCtrlBg.brighter(0.2f));
        g.fillEllipse(x - 4.5f, gy - 4.5f, 9.0f, 9.0f);
        g.setColour(hot ? kBgObsidian : kGold);
        g.drawEllipse(x - 4.5f, gy - 4.5f, 9.0f, 9.0f, 1.2f);
    }

    // Plot outer border
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(plot, 4.0f, 1.0f);
}

//==============================================================================
// BandStripWidget
//==============================================================================
BandStripWidget::BandStripWidget(NMBCompAudioProcessor& proc, int bandIndexIn)
    : processor(proc), bandIndex(bandIndexIn),
      bandColour(getBandColour(bandIndexIn)),
      bandAccentHex(getBandAccentHex(bandIndexIn))
{
    auto& apvts = processor.getState();
    const auto& ids = NMBComp::params::kBandIds[static_cast<size_t>(bandIndex)];

    soloBtn.getProperties().set("accent", "eab354");
    soloBtn.setTooltip("Solo this band");
    addAndMakeVisible(soloBtn);
    soloAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, ids.solo, soloBtn);

    bypassBtn.getProperties().set("accent", "e05252");
    bypassBtn.setTooltip("Bypass dynamics and tube colour on this band");
    addAndMakeVisible(bypassBtn);
    bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, ids.bypass, bypassBtn);

    modeBtn.getProperties().set("accent", bandAccentHex);
    modeBtn.setTooltip("Cycle band channel mode: Stereo (ST) / Mid (MID) / Side (SIDE)");
    modeBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const auto& bIds = NMBComp::params::kBandIds[static_cast<size_t>(bandIndex)];
        const int cur = nbundle::dsp::loadInt(st, bIds.mode, 0);
        const int next = (cur + 1) % NMBComp::params::kBandModeCount;
        nbundle::dsp::setParamPlain(st, bIds.mode, static_cast<float>(next));
        refreshFromState();
        if (onSelect)
            onSelect(bandIndex);
    };
    addAndMakeVisible(modeBtn);

    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    refreshFromState();
}

void BandStripWidget::setSelected(bool sel)
{
    if (selected != sel)
    {
        selected = sel;
        repaint();
    }
}

void BandStripWidget::setFreqRangeText(const juce::String& txt)
{
    if (freqRangeText != txt)
    {
        freqRangeText = txt;
        repaint();
    }
}

void BandStripWidget::setDynGainDb(float db)
{
    if (std::abs(dynGainDb - db) > 0.04f)
    {
        dynGainDb = db;
        repaint();
    }
}

void BandStripWidget::refreshFromState()
{
    auto& st = processor.getState();
    const auto& ids = NMBComp::params::kBandIds[static_cast<size_t>(bandIndex)];
    const int mode = std::clamp(nbundle::dsp::loadInt(st, ids.mode, 0), 0, NMBComp::params::kBandModeCount - 1);
    const int stage = nbundle::dsp::loadInt(st, NMBComp::params::kTube[static_cast<size_t>(bandIndex)].mode);
    if (stage != tubeMode)
    {
        tubeMode = stage;
        repaint();
    }
    modeBtn.setButtonText(NMBComp::params::kBandModeNames[static_cast<size_t>(mode)]);
    modeBtn.setToggleState(mode != NMBComp::params::kStereo, juce::dontSendNotification);
}

void BandStripWidget::mouseDown(const juce::MouseEvent&)
{
    if (onSelect)
        onSelect(bandIndex);
}

void BandStripWidget::resized()
{
    const int y = 10;
    const int h = 22;
    const int r = getWidth() - 8;
    modeBtn.setBounds(r - 36, y, 36, h);
    bypassBtn.setBounds(r - 60, y, 22, h);
    soloBtn.setBounds(r - 84, y, 22, h);
}

void BandStripWidget::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto f = getLocalBounds().toFloat();

    g.setGradientFill(juce::ColourGradient(selected ? kCardTop.brighter(0.08f) : kCardTop, f.getX(), f.getY(),
                                           kCardBg, f.getX(), f.getBottom(), false));
    g.fillRoundedRectangle(f, 6.0f);

    g.setColour(selected ? bandColour.withAlpha(0.90f) : kCardBorder);
    g.drawRoundedRectangle(f.reduced(0.5f), 6.0f, selected ? 1.4f : 1.0f);

    // Left colored indicator bar
    g.setColour(bandColour.withAlpha(selected ? 1.0f : 0.45f));
    g.fillRoundedRectangle(f.getX() + 3.0f, f.getY() + 5.0f, 3.5f, f.getHeight() - 10.0f, 1.5f);

    // Band title + frequency range
    g.setFont(makeUiFont(11.0f, true));
    g.setColour(selected ? bandColour.brighter(0.20f) : kTextMain);
    g.drawText(NMBComp::params::kBandShortNames[static_cast<size_t>(bandIndex)],
               12, 4, 48, 16, juce::Justification::centredLeft);

    if (tubeMode != nbundle::tube::off)
    {
        g.setFont(makeUiFont(9.0f, true));
        g.setColour(bandColour);
        const auto label = tubeMode == nbundle::tube::variMu ? "MU"
                         : tubeMode == nbundle::tube::line ? "LINE" : "COLOR";
        g.drawText(label, 54, 4, 44, 16, juce::Justification::centredLeft);
    }
    g.setFont(makeMonoFont(8.5f));
    g.setColour(kTextMuted);
    g.drawText(freqRangeText, 12, 19, 108, 13, juce::Justification::centredLeft);

    // Live GR / Boost numeric readout (cleanly left of S/B/ST buttons)
    const juce::String grTxt = (std::abs(dynGainDb) < 0.08f)
        ? "0.0 dB"
        : ((dynGainDb > 0.0f ? "+" : "") + juce::String(dynGainDb, 1) + " dB");
    g.setFont(makeMonoFont(9.6f, true));
    g.setColour(dynGainDb < -0.15f ? kAmber : (dynGainDb > 0.15f ? kEmerald : kTextDim));
    g.drawText(grTxt, 102, 7, 58, 16, juce::Justification::centredRight);

    // Mini horizontal bidirectional GR / boost meter bar along bottom
    const auto barRect = juce::Rectangle<float>(12.0f, f.getBottom() - 7.5f, 148.0f, 3.5f);
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(barRect, 1.5f);
    const float midX = barRect.getCentreX();
    const float norm = std::clamp(std::abs(dynGainDb) / 18.0f, 0.0f, 1.0f);
    const float span = norm * (barRect.getWidth() * 0.5f);
    if (dynGainDb < -0.08f)
    {
        g.setColour(kAmber);
        g.fillRoundedRectangle(midX - span, barRect.getY(), span, barRect.getHeight(), 1.5f);
    }
    else if (dynGainDb > 0.08f)
    {
        g.setColour(kEmerald);
        g.fillRoundedRectangle(midX, barRect.getY(), span, barRect.getHeight(), 1.5f);
    }
}

//==============================================================================
// NMBCompAudioProcessorEditor
//==============================================================================
NMBCompAudioProcessorEditor::NMBCompAudioProcessorEditor(NMBCompAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    addAndMakeVisible(tubePanel);
    auto& apvts = processor.getState();

    // Header Bar
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("solidOn", true);
    powerBtn.getProperties().set("accent", "eab354");
    powerBtn.setTooltip("Global bypass (smooth click-free crossfade)");
    addAndMakeVisible(powerBtn);
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NMBComp::params::kPower, powerBtn);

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

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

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

    savePresetBtn.setTooltip("Save current state as a user preset (.xml)");
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("accent", "eab354");
    slotBBtn.getProperties().set("accent", "eab354");
    slotABtn.setTooltip("Switch to compare slot A");
    slotBBtn.setTooltip("Switch to compare slot B");
    copyABBtn.setTooltip("Copy active slot to inactive slot");
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);

    undoBtn.setTooltip("Undo last parameter change");
    redoBtn.setTooltip("Redo last undone parameter change");
    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    phaseModeBtn.getProperties().set("accent", "42b8d4");
    phaseModeBtn.setTooltip("Toggle crossover mode: MIN (0-latency LR4) vs LIN (Linear-Phase 1025-tap FIR, 512 smp PDC)");
    phaseModeBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NMBComp::params::kPhaseMode, 0);
        nbundle::dsp::setParamPlain(processor.getState(), NMBComp::params::kPhaseMode, cur == 0 ? 1.0f : 0.0f);
        refreshControlStates();
    };
    addAndMakeVisible(phaseModeBtn);

    deltaBtn.getProperties().set("accent", "e87b4a");
    deltaBtn.setTooltip("Delta audition: listen to the exact difference (Wet - latency-aligned Dry)");
    addAndMakeVisible(deltaBtn);
    deltaAtt = std::make_unique<ButtonAttachment>(apvts, NMBComp::params::kDelta, deltaBtn);

    autoGainBtn.getProperties().set("accent", "42c288");
    autoGainBtn.setTooltip("BS.1770-4 K-weighted 1:1 loudness auto-gain match");
    addAndMakeVisible(autoGainBtn);
    autoGainAtt = std::make_unique<ButtonAttachment>(apvts, NMBComp::params::kAutoGain, autoGainBtn);

    extScBtn.getProperties().set("accent", "c78cff");
    extScBtn.setTooltip("Key multiband detectors from the external sidechain bus");
    addAndMakeVisible(extScBtn);
    extScAtt = std::make_unique<ButtonAttachment>(apvts, NMBComp::params::kExtSc, extScBtn);

    scaleBtn.setTooltip("Cycle UI scale: 75% / 100% / 125% / 150%");
    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<MultibandOledDisplay>(processor);
    oledDisplay->onBandSelected = [this](int b) { selectBand(b); };
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Band Strip Selector (4 bands)
    for (int b = 0; b < NMBComp::params::kNumBands; ++b)
    {
        auto strip = std::make_unique<BandStripWidget>(processor, b);
        strip->onSelect = [this](int idx) { selectBand(idx); };
        addAndMakeVisible(*strip);
        bandStrips[static_cast<size_t>(b)] = std::move(strip);
    }

    // Selected Band Card Header: ST | MID | SIDE segmented buttons
    for (int m = 0; m < NMBComp::params::kBandModeCount; ++m)
    {
        auto& btn = bandModeBtns[static_cast<size_t>(m)];
        btn.setButtonText(NMBComp::params::kBandModeNames[static_cast<size_t>(m)]);
        btn.setTooltip("Select channel processing mode for the active band (ST / MID / SIDE)");
        btn.onClick = [this, m]
        {
            const auto& ids = NMBComp::params::kBandIds[static_cast<size_t>(selectedBand)];
            nbundle::dsp::setParamPlain(processor.getState(), ids.mode, static_cast<float>(m));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    auto setupKnob = [this](juce::Slider& s, const juce::String& accent, bool bipolar, double defVal, const juce::String& tip)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        s.setTooltip(tip + " (Right-click to type exact value, double-click to reset)");
        addAndMakeVisible(s);
    };

    // Selected Band Knobs
    setupKnob(bandThreshSlider,   "eab354", false, -18.0, "Band downward compression threshold (dB)");
    setupKnob(bandRatioSlider,    "eab354", false,   2.5, "Band downward compression ratio (1:1..20:1)");
    setupKnob(bandKneeSlider,     "42c288", false,   6.0, "Band soft knee width (0..18 dB)");
    setupKnob(bandRangeSlider,    "e87b4a", false,  18.0, "Maximum downward gain reduction range (0..36 dB)");
    setupKnob(bandMakeupSlider,   "eab354", true,    0.0, "Band static makeup gain (-12..+18 dB)");
    setupKnob(bandAttackSlider,   "4ea8e8", false,  10.0, "Band attack time (0.1..150 ms)");
    setupKnob(bandReleaseSlider,  "4ea8e8", false, 120.0, "Band release time (10..1500 ms)");
    setupKnob(bandUpThreshSlider, "42c288", false, -36.0, "Upward compression / OTT lift threshold (-60..-6 dB)");
    setupKnob(bandUpAmountSlider, "f0a038", false,   0.0, "Upward compression / OTT lift depth (0..100%)");

    // Global / OTT & Mastering Card
    autoRelBtn.getProperties().set("accent", "4ea8e8");
    autoRelBtn.setTooltip("Program-dependent dual-stage Auto-Release across all 4 bands");
    addAndMakeVisible(autoRelBtn);
    autoRelAtt = std::make_unique<ButtonAttachment>(apvts, NMBComp::params::kAutoRel, autoRelBtn);

    setupKnob(ottSlider,        "f0a038", false,   0.0, "Global OTT depth macro: engages dual downward+upward punch");
    setupKnob(lookaheadSlider,  "42b8d4", false,   0.0, "PDC-compensated lookahead (0..10 ms) with raised-cosine envelope");
    setupKnob(stereoLinkSlider, "4ea8e8", false, 100.0, "Stereo detector link: 0% dual-mono to 100% linked");
    setupKnob(inGainSlider,     "eab354", true,    0.0, "Input trim gain (-18..+18 dB)");
    setupKnob(mixSlider,        "42c288", false, 100.0, "Latency-aligned parallel dry/wet mix (0..100%)");
    setupKnob(outGainSlider,    "eab354", true,    0.0, "Master output trim gain (-18..+18 dB)");

    ottAtt        = std::make_unique<SliderAttachment>(apvts, NMBComp::params::kOtt,        ottSlider);
    lookaheadAtt  = std::make_unique<SliderAttachment>(apvts, NMBComp::params::kLookahead,  lookaheadSlider);
    stereoLinkAtt = std::make_unique<SliderAttachment>(apvts, NMBComp::params::kStereoLink, stereoLinkSlider);
    inGainAtt     = std::make_unique<SliderAttachment>(apvts, NMBComp::params::kInGain,     inGainSlider);
    mixAtt        = std::make_unique<SliderAttachment>(apvts, NMBComp::params::kMix,        mixSlider);
    outGainAtt    = std::make_unique<SliderAttachment>(apvts, NMBComp::params::kOutGain,    outGainSlider);

    // Preset Browser
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nMBComp";
    adapter.filePatterns = "*.xml";
    adapter.listPresets = []() -> std::vector<nbundle::PresetEntry>
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < static_cast<int>(NMBComp::presets::kFactoryPresets.size()); ++i)
        {
            const auto& pr = NMBComp::presets::kFactoryPresets[static_cast<size_t>(i)];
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
        if (!processor.loadPresetFromFile(file))
        {
            statusOut = "Invalid preset file.";
            return false;
        }
        auto target = file;
        const auto userDir = getUserPresetDir();
        if (!file.isAChildOf(userDir))
        {
            auto dest = userDir.getChildFile(file.getFileName());
            if (!dest.hasFileExtension(".xml"))
                dest = dest.withFileExtension(".xml");
            if (file.copyFileTo(dest))
                target = dest;
        }
        currentUserPresetPath = target.getFullPathName();
        statusOut = "Imported " + target.getFileNameWithoutExtension();
        updatePresetDisplay();
        refreshControlStates();
        return true;
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this]
    {
        updatePresetDisplay();
        refreshControlStates();
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    selectBand(0);

    const float savedScale = nbundle::loadSavedUiScale("nMBComp", 1.0f);
    setSize(kBaseW, kBaseH);
    applyUiScale(nbundle::nearestScaleIndex(savedScale, kScales), false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NMBCompAudioProcessorEditor::~NMBCompAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NMBCompAudioProcessorEditor::getUserPresetDir()
{
    auto dir = nbundle::getCanonicalUserPresetsDir("nMBComp");
    dir.createDirectory();
    return dir;
}

void NMBCompAudioProcessorEditor::selectBand(int bandIdx)
{
    selectedBand = std::clamp(bandIdx, 0, NMBComp::params::kNumBands - 1);
    auto& apvts = processor.getState();
    const auto& ids = NMBComp::params::kBandIds[static_cast<size_t>(selectedBand)];
    const juce::String accent = getBandAccentHex(selectedBand);

    tubePanel.bind(apvts, NMBComp::params::kTube[static_cast<size_t>(selectedBand)],
                   NMBComp::params::kBandShortNames[static_cast<size_t>(selectedBand)], getBandColour(selectedBand));

    // Reset attachments before rebinding to avoid stale callbacks
    bandThreshAtt.reset();
    bandRatioAtt.reset();
    bandKneeAtt.reset();
    bandRangeAtt.reset();
    bandMakeupAtt.reset();
    bandAttackAtt.reset();
    bandReleaseAtt.reset();
    bandUpThreshAtt.reset();
    bandUpAmountAtt.reset();

    bandThreshSlider.getProperties().set("accent", accent);
    bandRatioSlider.getProperties().set("accent", accent);
    bandMakeupSlider.getProperties().set("accent", accent);
    bandAttackSlider.setDoubleClickReturnValue(true, NMBComp::params::kDefaultAttackMs[static_cast<size_t>(selectedBand)]);
    bandReleaseSlider.setDoubleClickReturnValue(true, NMBComp::params::kDefaultReleaseMs[static_cast<size_t>(selectedBand)]);

    bandThreshAtt   = std::make_unique<SliderAttachment>(apvts, ids.thresh,   bandThreshSlider);
    bandRatioAtt    = std::make_unique<SliderAttachment>(apvts, ids.ratio,    bandRatioSlider);
    bandKneeAtt     = std::make_unique<SliderAttachment>(apvts, ids.knee,     bandKneeSlider);
    bandRangeAtt    = std::make_unique<SliderAttachment>(apvts, ids.range,    bandRangeSlider);
    bandMakeupAtt   = std::make_unique<SliderAttachment>(apvts, ids.makeup,   bandMakeupSlider);
    bandAttackAtt   = std::make_unique<SliderAttachment>(apvts, ids.attack,   bandAttackSlider);
    bandReleaseAtt  = std::make_unique<SliderAttachment>(apvts, ids.release,  bandReleaseSlider);
    bandUpThreshAtt = std::make_unique<SliderAttachment>(apvts, ids.upThresh, bandUpThreshSlider);
    bandUpAmountAtt = std::make_unique<SliderAttachment>(apvts, ids.upAmount, bandUpAmountSlider);

    for (int m = 0; m < NMBComp::params::kBandModeCount; ++m)
        bandModeBtns[static_cast<size_t>(m)].getProperties().set("accent", accent);

    if (oledDisplay)
        oledDisplay->setSelectedBand(selectedBand);

    for (int b = 0; b < NMBComp::params::kNumBands; ++b)
    {
        if (bandStrips[static_cast<size_t>(b)])
            bandStrips[static_cast<size_t>(b)]->setSelected(b == selectedBand);
    }

    refreshControlStates();
    repaint(0, 368, kBaseW, kBaseH - 368);
}

void NMBCompAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    setSize(kBaseW, kBaseH);
    if (persist)
        nbundle::saveUiScale("nMBComp", s);
}

void NMBCompAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nMBComp Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NMBCompAudioProcessorEditor> safeThis(this);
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

void NMBCompAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NMBCompAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const bool isLin = (nbundle::dsp::loadInt(apvts, NMBComp::params::kPhaseMode, 0) == NMBComp::params::kLinPhase);
    phaseModeBtn.setButtonText(isLin ? "LIN PH" : "MIN PH");
    phaseModeBtn.setToggleState(isLin, juce::dontSendNotification);

    const float f1 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover1, 140.0f);
    const float f2 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover2, 1000.0f);
    const float f3 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover3, 5500.0f);

    for (int b = 0; b < NMBComp::params::kNumBands; ++b)
    {
        if (auto* strip = bandStrips[static_cast<size_t>(b)].get())
        {
            strip->setFreqRangeText(formatBandRange(b, f1, f2, f3));
            strip->setDynGainDb(currentMeters.bandDynGainDb[static_cast<size_t>(b)]);
            strip->refreshFromState();
        }
    }

    const auto& ids = NMBComp::params::kBandIds[static_cast<size_t>(selectedBand)];
    const int bMode = std::clamp(nbundle::dsp::loadInt(apvts, ids.mode, 0), 0, NMBComp::params::kBandModeCount - 1);
    for (int m = 0; m < NMBComp::params::kBandModeCount; ++m)
        bandModeBtns[static_cast<size_t>(m)].setToggleState(m == bMode, juce::dontSendNotification);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NMBCompAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          currentMeters.maxGrDb, true);
    refreshControlStates();

    auto& apvts = processor.getState();
    const std::array<double, 20> curUiState {
        bandThreshSlider.getValue(),
        bandRatioSlider.getValue(),
        bandKneeSlider.getValue(),
        bandRangeSlider.getValue(),
        bandMakeupSlider.getValue(),
        bandAttackSlider.getValue(),
        bandReleaseSlider.getValue(),
        bandUpThreshSlider.getValue(),
        bandUpAmountSlider.getValue(),
        ottSlider.getValue(),
        lookaheadSlider.getValue(),
        stereoLinkSlider.getValue(),
        inGainSlider.getValue(),
        mixSlider.getValue(),
        outGainSlider.getValue(),
        static_cast<double>(selectedBand),
        static_cast<double>(nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover1, 140.0f)),
        static_cast<double>(nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover2, 1000.0f)),
        static_cast<double>(nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover3, 5500.0f)),
        static_cast<double>(nbundle::dsp::loadBool(apvts, NMBComp::params::kBandIds[static_cast<size_t>(selectedBand)].bypass, false) ? 1 : 0)
    };

    if (!uiStateInitialized || curUiState != lastUiState)
    {
        lastUiState = curUiState;
        uiStateInitialized = true;
        repaint(0, 368, kBaseW, kBaseH - 368);
    }
}

void NMBCompAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;

    g.fillAll(kBgObsidian);

    // Unified 46 px Header Bar
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 46);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(46, 0.0f, static_cast<float>(kBaseW));
    drawBrandBadge(g, { 12, 4, 152, 38 }, "nMBComp", "MULTIBAND DYNAMICS");

    // Selected Band Card (Left)
    auto& apvts = processor.getState();
    const float f1 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover1, 140.0f);
    const float f2 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover2, 1000.0f);
    const float f3 = nbundle::dsp::loadFloat(apvts, NMBComp::params::kXover3, 5500.0f);
    const bool bandByp = nbundle::dsp::loadBool(apvts, NMBComp::params::kBandIds[static_cast<size_t>(selectedBand)].bypass, false);
    const juce::String bandTitle = juce::String("BAND ") + juce::String(selectedBand + 1)
        + " - " + NMBComp::params::kBandLongNames[static_cast<size_t>(selectedBand)]
        + " DYNAMICS  (" + formatBandRange(selectedBand, f1, f2, f3) + ")"
        + (bandByp ? "  [BYPASSED]" : "");
    nbundle::drawCard(g, { 12, 370, 644, 238 }, bandTitle, getBandColour(selectedBand));

    // Global / OTT / Mastering Card (Right)
    const bool ottActive = ottSlider.getValue() > 0.5;
    nbundle::drawCard(g, { 664, 370, 404, 238 }, "GLOBAL - OTT & MASTERING",
                      ottActive ? kAmber : kGold);

    // Selected Band Knob Readouts
    nbundle::drawKnobReadout(g, bandThreshSlider,   "THRESH",    nbundle::fmtDb(bandThreshSlider.getValue(), false));
    nbundle::drawKnobReadout(g, bandRatioSlider,    "RATIO",     juce::String(bandRatioSlider.getValue(), 2) + ":1");
    nbundle::drawKnobReadout(g, bandKneeSlider,     "KNEE",      nbundle::fmtDb(bandKneeSlider.getValue(), false));
    nbundle::drawKnobReadout(g, bandRangeSlider,    "RANGE",     nbundle::fmtDb(bandRangeSlider.getValue(), false));
    nbundle::drawKnobReadout(g, bandMakeupSlider,   "MAKEUP",    nbundle::fmtDb(bandMakeupSlider.getValue(), true));

    nbundle::drawKnobReadout(g, bandAttackSlider,   "ATTACK",    nbundle::fmtMs(bandAttackSlider.getValue()));
    nbundle::drawKnobReadout(g, bandReleaseSlider,  "RELEASE",   nbundle::fmtMs(bandReleaseSlider.getValue()));
    nbundle::drawKnobReadout(g, bandUpThreshSlider, "UP THRESH", nbundle::fmtDb(bandUpThreshSlider.getValue(), false));
    nbundle::drawKnobReadout(g, bandUpAmountSlider, "UP AMOUNT", nbundle::fmtPct(bandUpAmountSlider.getValue()));

    // Global Knob Readouts
    nbundle::drawKnobReadout(g, ottSlider,        "OTT DEPTH",   nbundle::fmtPct(ottSlider.getValue()));
    nbundle::drawKnobReadout(g, lookaheadSlider,  "LOOKAHEAD",   nbundle::fmtMs(lookaheadSlider.getValue()));
    nbundle::drawKnobReadout(g, stereoLinkSlider, "STEREO LINK", nbundle::fmtPct(stereoLinkSlider.getValue()));
    nbundle::drawKnobReadout(g, inGainSlider,     "IN GAIN",     nbundle::fmtDb(inGainSlider.getValue(), true));
    nbundle::drawKnobReadout(g, mixSlider,        "MIX",         nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outGainSlider,    "OUT GAIN",    nbundle::fmtDb(outGainSlider.getValue(), true));
}

void NMBCompAudioProcessorEditor::resized()
{
    // Header Bar (y = 0..46)
    tubePanel.setBounds(12, 616, kBaseW - 24, 96);
    powerBtn.setBounds(168, 10, 28, 26);
    prevPresetBtn.setBounds(202, 10, 24, 26);
    presetDisplay.setBounds(228, 9, 254, 28);
    nextPresetBtn.setBounds(484, 10, 24, 26);
    savePresetBtn.setBounds(514, 10, 46, 26);

    slotABtn.setBounds(568, 10, 24, 26);
    copyABBtn.setBounds(594, 10, 20, 26);
    slotBBtn.setBounds(616, 10, 24, 26);
    undoBtn.setBounds(648, 10, 44, 26);
    redoBtn.setBounds(694, 10, 44, 26);

    phaseModeBtn.setBounds(746, 10, 68, 26);
    deltaBtn.setBounds(820, 10, 56, 26);
    autoGainBtn.setBounds(882, 10, 54, 26);
    extScBtn.setBounds(942, 10, 64, 26);
    scaleBtn.setBounds(1014, 10, 54, 26);

    // Upper Deck (y = 54..310)
    if (oledDisplay)
        oledDisplay->setBounds(12, 54, 974, 256);
    meterBridge.setBounds(994, 54, 74, 256);

    // Band Strip Selector (y = 318..362, 4 x 258 px with 8 px gaps)
    const int stripW = 258;
    const int stripGap = 8;
    for (int b = 0; b < NMBComp::params::kNumBands; ++b)
    {
        if (bandStrips[static_cast<size_t>(b)])
            bandStrips[static_cast<size_t>(b)]->setBounds(12 + b * (stripW + stripGap), 318, stripW, 44);
    }

    // Left Card: Selected Band Dynamics (x = 12..656, y = 370..608)
    // Header-right ST | MID | SIDE segmented selector
    bandModeBtns[0].setBounds(504, 376, 44, 20);
    bandModeBtns[1].setBounds(552, 376, 46, 20);
    bandModeBtns[2].setBounds(602, 376, 46, 20);

    const int kSize = 52;
    const int row1Y = 418;
    const int row2Y = 518;

    const int step5 = 124;
    bandThreshSlider.setBounds(48 + 0 * step5, row1Y, kSize, kSize);
    bandRatioSlider.setBounds (48 + 1 * step5, row1Y, kSize, kSize);
    bandKneeSlider.setBounds  (48 + 2 * step5, row1Y, kSize, kSize);
    bandRangeSlider.setBounds (48 + 3 * step5, row1Y, kSize, kSize);
    bandMakeupSlider.setBounds(48 + 4 * step5, row1Y, kSize, kSize);

    const int step4 = 152;
    bandAttackSlider.setBounds  (74 + 0 * step4, row2Y, kSize, kSize);
    bandReleaseSlider.setBounds (74 + 1 * step4, row2Y, kSize, kSize);
    bandUpThreshSlider.setBounds(74 + 2 * step4, row2Y, kSize, kSize);
    bandUpAmountSlider.setBounds(74 + 3 * step4, row2Y, kSize, kSize);

    // Right Card: Global / OTT & Mastering (x = 664..1068, y = 370..608)
    autoRelBtn.setBounds(978, 376, 80, 20);

    const int gStep = 126;
    ottSlider.setBounds       (706 + 0 * gStep, row1Y, kSize, kSize);
    lookaheadSlider.setBounds (706 + 1 * gStep, row1Y, kSize, kSize);
    stereoLinkSlider.setBounds(706 + 2 * gStep, row1Y, kSize, kSize);

    inGainSlider.setBounds (706 + 0 * gStep, row2Y, kSize, kSize);
    mixSlider.setBounds    (706 + 1 * gStep, row2Y, kSize, kSize);
    outGainSlider.setBounds(706 + 2 * gStep, row2Y, kSize, kSize);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

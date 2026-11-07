#include "ScopeView.h"

#include "Theme.h"

using namespace NDuck::theme;

namespace
{
float autoScale(float peak)
{
    // Keep quiet signals visible, never blow up silence (below -34 dB the picture fades out).
    return 0.92f / juce::jmax(0.02f, peak);
}
} // namespace

ScopeView::ScopeView(NDuck::DuckAnalysis& a) : analysis(a)
{
    for (auto& v : lo) v.assign(kBins, 0.0f);
    for (auto& v : hi) v.assign(kBins, 0.0f);
    setInterceptsMouseClicks(false, false);
}

void ScopeView::setShown(Trace trace, bool shown)
{
    show[static_cast<size_t>(trace)] = shown;
    repaint();
}

void ScopeView::refresh()
{
    if (!frozen)
    {
        const auto& scope = analysis.getBeatScope();
        for (int s = 0; s < 4; ++s)
            for (int i = 0; i < kBins; ++i)
            {
                lo[static_cast<size_t>(s)][static_cast<size_t>(i)] = scope.getLo(s, i);
                hi[static_cast<size_t>(s)][static_cast<size_t>(i)] = scope.getHi(s, i);
            }
    }

    repaint();
}

void ScopeView::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(glass);
    g.fillRoundedRectangle(bounds, 4.0f);
    drawOutline(g, bounds, 4.0f);

    const auto plot = bounds.reduced(10.0f, 12.0f).withTrimmedBottom(14.0f);

    // Beat grid: 4 subdivisions per beat.
    const int lines = juce::jmax(1, juce::roundToInt(beatsInWindow * 4.0));
    for (int i = 0; i <= lines; ++i)
    {
        const float x = plot.getX() + plot.getWidth() * static_cast<float>(i) / static_cast<float>(lines);
        g.setColour(grid.withAlpha(i % 4 == 0 ? 0.45f : 0.15f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
    }
    g.setColour(grid.withAlpha(0.4f));
    g.drawHorizontalLine(juce::roundToInt(plot.getCentreY()), plot.getX(), plot.getRight());

    // One scale for all audio traces so kick and bass levels compare honestly.
    float peak = 0.0f;
    for (int s = 0; s < 3; ++s)
        if (show[static_cast<size_t>(s)])
            for (int i = 0; i < kBins; ++i)
                peak = juce::jmax(peak, std::abs(lo[static_cast<size_t>(s)][static_cast<size_t>(i)]), std::abs(hi[static_cast<size_t>(s)][static_cast<size_t>(i)]));
    const float scale = autoScale(peak);

    const juce::Colour colours[] { scColour, preColour, postColour };
    for (int s = 0; s < 3; ++s)
    {
        if (!show[static_cast<size_t>(s)])
            continue;

        const auto& l = lo[static_cast<size_t>(s)];
        const auto& h = hi[static_cast<size_t>(s)];
        drawWaveTrace(g, plot, kBins, [&l] (int i) { return l[static_cast<size_t>(i)]; }, [&h] (int i) { return h[static_cast<size_t>(i)]; },
                      scale, colours[s], s == sc ? 0.3f : 0.25f);
    }

    if (show[shape])
    {
        juce::Path path;
        const auto& gain = lo[shape];
        for (int i = 0; i < kBins; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * static_cast<float>(i) / static_cast<float>(kBins - 1);
            const float y = plot.getBottom() - juce::jlimit(0.0f, 1.0f, gain[static_cast<size_t>(i)]) * plot.getHeight();
            if (i == 0) path.startNewSubPath(x, y); else path.lineTo(x, y);
        }
        g.setColour(accent);
        g.strokePath(path, juce::PathStrokeType(2.0f));
    }

    // Legend + window.
    auto legend = juce::Rectangle<float>(plot.getX(), bounds.getBottom() - 20.0f, 300.0f, 14.0f);
    const char* names[] { "SC", "PRE", "POST", "SHAPE" };
    const juce::Colour legendColours[] { scColour, preColour, postColour, accent };
    g.setFont(font(10.0f, juce::Font::bold));
    for (int s = 0; s < 4; ++s)
    {
        if (!show[static_cast<size_t>(s)])
            continue;
        g.setColour(legendColours[s]);
        g.fillRect(legend.getX(), legend.getCentreY() - 1.0f, 12.0f, 2.5f);
        g.drawText(names[s], legend.withTrimmedLeft(16.0f).withWidth(44.0f), juce::Justification::centredLeft);
        legend.removeFromLeft(60.0f);
    }

    g.setColour(frozen ? accentBright : textDim);
    g.drawText(frozen ? "FROZEN  " + windowLabel : windowLabel, juce::Rectangle<float>(plot.getRight() - 160.0f, bounds.getBottom() - 20.0f, 160.0f, 14.0f),
               juce::Justification::centredRight);
}

void CurveBackground::update(const NDuck::DuckAnalysis::CurveScope& scope, bool rotateOn, float rotateDeg)
{
    using A = NDuck::DuckAnalysis;
    const float angle = juce::degreesToRadians(rotateDeg);
    const float c = std::cos(angle), s = std::sin(angle);
    const float glide = initialised ? kGlide : 1.0f;

    float peak = 0.0f;
    for (int i = 0; i < kBins; ++i)
    {
        const float targetKick = scope.getValue(A::curveSc, i);
        const float targetBass = rotateOn ? c * scope.getValue(A::curveTrackRe, i) + s * scope.getValue(A::curveTrackIm, i)
                                          : scope.getValue(A::curveTrack, i);
        kick[static_cast<size_t>(i)] += glide * (targetKick - kick[static_cast<size_t>(i)]);
        bass[static_cast<size_t>(i)] += glide * (targetBass - bass[static_cast<size_t>(i)]);
        peak = juce::jmax(peak, std::abs(targetKick), std::abs(targetBass));
    }

    // The scale glides too, so quiet passages fade instead of jumping.
    const float targetScale = autoScale(peak);
    scale = initialised ? scale + kGlide * (targetScale - scale) : targetScale;
    initialised = true;
}

void CurveBackground::paint(juce::Graphics& g, juce::Rectangle<float> area) const
{
    if (!initialised)
        return;

    const auto lane = area.reduced(0.0f, area.getHeight() * 0.06f);
    const float centre = lane.getCentreY();
    const float half = lane.getHeight() * 0.5f;

    const auto drawSignal = [&] (const std::array<float, kBins>& values, juce::Colour colour)
    {
        juce::Path path;
        for (int i = 0; i < kBins; ++i)
        {
            const float x = lane.getX() + lane.getWidth() * static_cast<float>(i) / static_cast<float>(kBins - 1);
            const float y = centre - juce::jlimit(-1.0f, 1.0f, values[static_cast<size_t>(i)] * scale) * half;
            if (i == 0) path.startNewSubPath(x, y); else path.lineTo(x, y);
        }
        g.setColour(colour.withAlpha(0.9f));
        g.strokePath(path, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved));
    };

    drawSignal(bass, postColour);
    drawSignal(kick, scColour);
}

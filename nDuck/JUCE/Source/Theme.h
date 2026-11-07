#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Colours and drawing helpers shared with the nComp look (dark panels, amber accent). */
namespace NDuck::theme
{
inline juce::Colour lift(juce::Colour colour, float amount = 0.10f)
{
    const auto up = [amount] (float c) { return juce::jlimit(0.0f, 1.0f, c + (1.0f - c) * amount); };
    return juce::Colour::fromFloatRGBA(up(colour.getFloatRed()), up(colour.getFloatGreen()), up(colour.getFloatBlue()), colour.getFloatAlpha());
}

inline const juce::Colour background = lift(juce::Colour::fromRGB(16, 18, 22));
inline const juce::Colour body = lift(juce::Colour::fromRGB(23, 26, 31));
inline const juce::Colour section = lift(juce::Colour::fromRGB(31, 35, 41));
inline const juce::Colour toolbar = lift(juce::Colour::fromRGB(22, 25, 29));
inline const juce::Colour glass = lift(juce::Colour::fromRGB(18, 21, 26));
inline const juce::Colour outlineDark = juce::Colour::fromRGB(13, 16, 20);
inline const juce::Colour outlineLight = juce::Colour::fromRGB(77, 83, 92).withAlpha(0.25f);
inline const juce::Colour accent = juce::Colour::fromRGB(228, 166, 70);
inline const juce::Colour accentBright = juce::Colour::fromRGB(241, 188, 97);
inline const juce::Colour text = juce::Colour::fromRGB(238, 236, 228);
inline const juce::Colour textDim = juce::Colour::fromRGB(160, 162, 166);
inline const juce::Colour grid = juce::Colour::fromRGB(71, 76, 86);

// Signal colours (scope, analyzer)
inline const juce::Colour scColour = juce::Colour::fromRGB(236, 104, 122);   // kick / sidechain
inline const juce::Colour preColour = juce::Colour::fromRGB(132, 186, 110);  // track before ducking
inline const juce::Colour postColour = juce::Colour::fromRGB(150, 196, 240); // track after ducking
inline const juce::Colour good = juce::Colour::fromRGB(132, 206, 110);
inline const juce::Colour warn = juce::Colour::fromRGB(236, 196, 92);
inline const juce::Colour bad = juce::Colour::fromRGB(236, 104, 122);

inline juce::Font font(float height, int style = juce::Font::plain)
{
    return juce::Font(juce::FontOptions(height, style));
}

inline void drawOutline(juce::Graphics& g, juce::Rectangle<float> area, float corner)
{
    g.setColour(outlineDark);
    g.drawRoundedRectangle(area, corner, 1.0f);
    g.setColour(outlineLight);
    g.drawRoundedRectangle(area.reduced(1.0f), juce::jmax(0.0f, corner - 1.0f), 1.0f);
}

inline void drawPanel(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fill, float corner = 6.0f)
{
    g.setColour(fill);
    g.fillRoundedRectangle(area, corner);
    g.setColour(fill.brighter(0.14f).withAlpha(0.22f));
    g.drawLine(area.getX() + 1.0f, area.getY() + 1.0f, area.getRight() - 1.0f, area.getY() + 1.0f, 1.0f);
    drawOutline(g, area, corner);
}

inline void drawShadowedText(juce::Graphics& g, const juce::String& s, juce::Rectangle<float> area,
                             juce::Justification just, const juce::Font& f, juce::Colour colour)
{
    g.setFont(f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawFittedText(s, area.translated(0.0f, 1.0f).toNearestInt(), just, 1);
    g.setColour(colour);
    g.drawFittedText(s, area.toNearestInt(), just, 1);
}

inline void drawSectionTitle(juce::Graphics& g, juce::Rectangle<float> panel, const juce::String& title)
{
    drawShadowedText(g, title, { panel.getX() + 12.0f, panel.getY() + 8.0f, 160.0f, 14.0f },
                     juce::Justification::centredLeft, font(10.5f, juce::Font::bold), text.withAlpha(0.85f));
}
/** Draws a min/max waveform trace. lo/hi give the bin range for bin i; scale maps amplitude to half height. */
template <typename LoFn, typename HiFn>
inline void drawWaveTrace(juce::Graphics& g, juce::Rectangle<float> area, int numBins, LoFn&& lo, HiFn&& hi,
                          float scale, juce::Colour colour, float fillAlpha = 0.35f)
{
    if (numBins < 2 || area.isEmpty())
        return;

    const float centre = area.getCentreY();
    const float half = area.getHeight() * 0.5f;
    juce::Path top;

    for (int i = 0; i < numBins; ++i)
    {
        const float x = area.getX() + area.getWidth() * static_cast<float>(i) / static_cast<float>(numBins - 1);
        const float y = centre - juce::jlimit(-1.0f, 1.0f, hi(i) * scale) * half;
        if (i == 0) top.startNewSubPath(x, y); else top.lineTo(x, y);
    }

    juce::Path fill(top);
    for (int i = numBins - 1; i >= 0; --i)
    {
        const float x = area.getX() + area.getWidth() * static_cast<float>(i) / static_cast<float>(numBins - 1);
        fill.lineTo(x, centre - juce::jlimit(-1.0f, 1.0f, lo(i) * scale) * half);
    }
    fill.closeSubPath();

    g.setColour(colour.withAlpha(fillAlpha));
    g.fillPath(fill);
    g.setColour(colour.withAlpha(juce::jmin(1.0f, fillAlpha + 0.45f)));
    g.strokePath(fill, juce::PathStrokeType(1.0f));
}
} // namespace NDuck::theme

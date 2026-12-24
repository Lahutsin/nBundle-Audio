#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace nbundle::theme
{
// Canonical nBundle Audio "Obsidian & Champagne Gold" palette
inline const juce::Colour kBgObsidian   { 0xff0d0f13 }; // Deep obsidian chassis
inline const juce::Colour kBgHeader     { 0xff12151c }; // Top toolbar surface
inline const juce::Colour kSurfaceWell  { 0xff0a0c10 }; // Recessed OLED / plot / input well
inline const juce::Colour kCardBg       { 0xff141820 }; // Primary module card surface
inline const juce::Colour kCardTop      { 0xff1b212d }; // Subtle top sheen for module gradient
inline const juce::Colour kCtrlBg       { 0xff191e28 }; // Raised controls / buttons / caps
inline const juce::Colour kCardBorder   { 0xff252c39 }; // Structural hairline border
inline const juce::Colour kBorderLight  { 0xff3b4457 }; // Hover / specular border highlight
inline const juce::Colour kTextMain     { 0xffe8ecf2 }; // Crisp off-white primary text
inline const juce::Colour kTextMuted    { 0xff8b94a5 }; // Cool-slate secondary labels
inline const juce::Colour kTextDim      { 0xff626b7c }; // Subtle tertiary text
inline const juce::Colour kHighlightTop { 0x12ffffff }; // 1px inner top specular edge
inline const juce::Colour kShadowDeep   { 0x66000000 }; // Grounded drop shadow

inline const juce::Colour kGold         { 0xffeab354 }; // Signature Champagne Gold
inline const juce::Colour kGoldBright   { 0xfff5c970 }; // Hover / bright gold
inline const juce::Colour kCoral        { 0xffe87b4a }; // Warm copper / LF
inline const juce::Colour kSky          { 0xff4ea8e8 }; // Sapphire / LMF / secondary accent
inline const juce::Colour kEmerald      { 0xff42c288 }; // Studio emerald / HMF / active green
inline const juce::Colour kAmber        { 0xfff0a038 }; // Dynamic / warm amber
inline const juce::Colour kCyan         { 0xff42b8d4 }; // Cyan / utility accent
inline const juce::Colour kRedAlert     { 0xffe05252 }; // Clip / warning red
inline const juce::Colour kModAccent    { 0xffc78cff }; // Modulation orchid-violet

// Crisp UI font & tabular monospace font (eliminates numeric readout jitter)
inline juce::Font makeUiFont(float size, bool bold = false)
{
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font makeMonoFont(float size, bool bold = false)
{
    auto opts = juce::FontOptions(juce::Font::getDefaultMonospacedFontName(),
                                  size,
                                  bold ? juce::Font::bold : juce::Font::plain);
    return juce::Font(opts);
}

inline void drawBrandBadge(juce::Graphics& g,
                           juce::Rectangle<int> bounds,
                           const juce::String& name,
                           const juce::String& subtitle)
{
    auto area = bounds;
    auto titleArea = area.removeFromTop(juce::roundToInt(bounds.getHeight() * 0.62f));
    g.setColour(kTextMain);
    g.setFont(makeUiFont(20.0f, true));
    g.drawFittedText(name, titleArea, juce::Justification::bottomLeft, 1);

    g.setColour(kGold);
    g.setFont(makeUiFont(8.5f, true));
    g.drawFittedText(subtitle.toUpperCase(), area, juce::Justification::topLeft, 1);
}

// Recessed flagship OLED display frame with subtle inner vignette, glass sheen, and hairline bezel.
inline void drawOledFrame(juce::Graphics& g,
                          juce::Rectangle<float> bounds,
                          juce::Colour accent = kGold,
                          float cornerRadius = 7.0f)
{
    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.22f), bounds.getX(), bounds.getY(),
                                           kSurfaceWell.brighter(0.06f), bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle(bounds, cornerRadius);

    // Subtle top inner glass sheen
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.035f), bounds.getX(), bounds.getY(),
                                           juce::Colours::transparentWhite, bounds.getX(), bounds.getY() + 26.0f, false));
    g.fillRoundedRectangle(bounds.withHeight(std::min(26.0f, bounds.getHeight())), cornerRadius);

    // Subtle recessed inner top shadow
    g.setColour(juce::Colours::black.withAlpha(0.50f));
    g.drawRoundedRectangle(bounds.reduced(1.2f), std::max(1.0f, cornerRadius - 1.0f), 1.0f);

    // Crisp outer hairline + subtle accent glint
    g.setColour(kCardBorder.interpolatedWith(accent, 0.16f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), cornerRadius, 1.0f);
}

// Two-pass premium curve glow + crisp core for EQ, dynamics, phase, and envelope plots.
inline void drawGlowingPath(juce::Graphics& g,
                            const juce::Path& path,
                            juce::Colour colour,
                            float coreThickness = 2.0f,
                            float glowAlpha = 0.22f)
{
    if (path.isEmpty())
        return;
    g.setColour(colour.withMultipliedAlpha(glowAlpha));
    g.strokePath(path, juce::PathStrokeType(coreThickness * 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(colour);
    g.strokePath(path, juce::PathStrokeType(coreThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace nbundle::theme

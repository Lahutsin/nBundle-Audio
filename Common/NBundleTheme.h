#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace nbundle::theme
{
// Canonical nBundle Audio "Obsidian & Champagne Gold" palette
inline const juce::Colour kBgObsidian   { 0xff0d0f13 }; // Deep obsidian chassis
inline const juce::Colour kBgHeader     { 0xff12151c }; // Top toolbar surface
inline const juce::Colour kSurfaceWell  { 0xff0a0c10 }; // Recessed OLED / plot / input well
inline const juce::Colour kCardBg       { 0xff141820 }; // Primary module card surface
inline const juce::Colour kCardTop      { 0xff1a1f2a }; // Subtle top sheen for module gradient
inline const juce::Colour kCtrlBg       { 0xff191e28 }; // Raised controls / buttons / caps
inline const juce::Colour kCardBorder   { 0xff242a36 }; // Structural hairline border
inline const juce::Colour kBorderLight  { 0xff363e4f }; // Hover / specular border highlight
inline const juce::Colour kTextMain     { 0xffe8ecf2 }; // Crisp off-white primary text
inline const juce::Colour kTextMuted    { 0xff8b94a5 }; // Cool-slate secondary labels
inline const juce::Colour kTextDim      { 0xff626b7c }; // Subtle tertiary text

inline const juce::Colour kGold         { 0xffeab354 }; // Signature Champagne Gold
inline const juce::Colour kGoldBright   { 0xfff5c970 }; // Hover / bright gold
inline const juce::Colour kCoral        { 0xffe87b4a }; // Warm copper / LF
inline const juce::Colour kSky          { 0xff4ea8e8 }; // Sapphire / LMF / secondary accent
inline const juce::Colour kEmerald      { 0xff42c288 }; // Studio emerald / HMF / active green
inline const juce::Colour kAmber        { 0xfff0a038 }; // Dynamic / warm amber
inline const juce::Colour kCyan         { 0xff42b8d4 }; // Cyan / utility accent
inline const juce::Colour kRedAlert     { 0xffe05252 }; // Clip / warning red
inline const juce::Colour kModAccent    { 0xffc78cff }; // Modulation orchid-violet

inline void drawBrandBadge(juce::Graphics& g,
                           juce::Rectangle<int> bounds,
                           const juce::String& name,
                           const juce::String& subtitle)
{
    auto area = bounds;
    auto titleArea = area.removeFromTop(juce::roundToInt(bounds.getHeight() * 0.62f));
    g.setColour(kTextMain);
    g.setFont(juce::Font(juce::FontOptions(20.0f, juce::Font::bold)));
    g.drawFittedText(name, titleArea, juce::Justification::bottomLeft, 1);

    g.setColour(kGold);
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.drawFittedText(subtitle.toUpperCase(), area, juce::Justification::topLeft, 1);
}
} // namespace nbundle::theme

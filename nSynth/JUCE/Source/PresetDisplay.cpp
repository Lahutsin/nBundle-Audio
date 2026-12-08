#include "PresetDisplay.h"
#include "UiPalette.h"

using namespace nSynth::ui;

void PresetDisplay::setContent (const juce::String& newTag, const juce::String& newName, const juce::String& newDetail,
                                juce::Colour newAccent)
{
    if (newTag == tag && newName == name && newDetail == detail && newAccent == accent)
        return;
    tag = newTag;
    name = newName;
    detail = newDetail;
    accent = newAccent;
    repaint();
}

void PresetDisplay::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool hot = isMouseOver();

    // Recessed OLED display well with subtle glass sheen
    g.setGradientFill (juce::ColourGradient (kSurfaceWell.darker (0.15f), r.getX(), r.getY(),
                                             kSurfaceWell.brighter (hot ? 0.08f : 0.04f), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.0f);

    // Subtle inner top shadow for recessed screen depth
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.0f), r.getX() + 4.0f, r.getRight() - 4.0f);

    // Crisp outline with accent highlight on hover
    g.setColour (hot ? accent.withAlpha (0.85f) : kOutlineLight.withAlpha (0.75f));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);

    auto area = getLocalBounds().reduced (9, 0);
    // Clean minimal chevron
    const auto arrowArea = area.removeFromRight (14).toFloat().withSizeKeepingCentre (8.0f, 4.5f);
    juce::Path chevron;
    chevron.startNewSubPath (arrowArea.getTopLeft());
    chevron.lineTo (arrowArea.getCentreX(), arrowArea.getBottom());
    chevron.lineTo (arrowArea.getTopRight());
    g.setColour (hot ? accent : kTextDim);
    g.strokePath (chevron, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setFont (juce::Font (juce::FontOptions (9.8f)).boldened());
    const int tagWidth = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), tag) + 12;
    const auto tagArea = area.removeFromLeft (tagWidth).withSizeKeepingCentre (tagWidth, 17).toFloat();
    g.setColour (accent.withAlpha (0.18f));
    g.fillRoundedRectangle (tagArea, 3.5f);
    g.setColour (accent.withAlpha (0.55f));
    g.drawRoundedRectangle (tagArea, 3.5f, 0.8f);
    g.setColour (accent.brighter (0.25f));
    g.drawText (tag, tagArea, juce::Justification::centred);
    area.removeFromLeft (9);

    if (detail.isNotEmpty())
    {
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.setColour (kTextDim);
        const int w = juce::jmin (area.getWidth() / 3, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), detail) + 6);
        g.drawText (detail, area.removeFromRight (w), juce::Justification::centredRight);
    }
    g.setFont (juce::Font (juce::FontOptions (14.0f)).boldened());
    g.setColour (kText);
    g.drawFittedText (name, area, juce::Justification::centredLeft, 1, 0.75f);
}

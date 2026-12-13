#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include "NBundleTheme.h"

namespace nbundle
{
// Unified OLED preset display bar for the header of nBundle Audio plugins.
// Shows a tag pill (FACTORY / USER / CUSTOM), the preset name, optional category detail,
// and opens the overlay PresetBrowser when clicked.
class PresetDisplay : public juce::Component,
                      public juce::SettableTooltipClient
{
public:
    PresetDisplay()
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTooltip("Click to browse presets");
    }

    void setContent(const juce::String& newTag,
                    const juce::String& newName,
                    const juce::String& newDetail = {},
                    juce::Colour newAccent = theme::kGold)
    {
        if (newTag == tag && newName == name && newDetail == detail && newAccent == accent)
            return;
        tag = newTag;
        name = newName;
        detail = newDetail;
        accent = newAccent;
        repaint();
    }

    juce::String getPresetName() const { return name; }

    void paint(juce::Graphics& g) override
    {
        using namespace theme;
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        const bool hot = isMouseOver();

        // Recessed OLED display well with subtle glass sheen
        g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.15f), r.getX(), r.getY(),
                                               kSurfaceWell.brighter(hot ? 0.10f : 0.04f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle(r, 5.0f);

        // Subtle inner top shadow for recessed depth
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.drawHorizontalLine(juce::roundToInt(r.getY() + 1.0f), r.getX() + 4.0f, r.getRight() - 4.0f);

        // Crisp outline with gold highlight on hover
        g.setColour(hot ? accent.withAlpha(0.85f) : kBorderLight.withAlpha(0.75f));
        g.drawRoundedRectangle(r, 5.0f, 1.0f);

        auto area = getLocalBounds().reduced(9, 0);

        // Clean minimal chevron on the right
        const auto arrowArea = area.removeFromRight(14).toFloat().withSizeKeepingCentre(8.0f, 4.5f);
        juce::Path chevron;
        chevron.startNewSubPath(arrowArea.getTopLeft());
        chevron.lineTo(arrowArea.getCentreX(), arrowArea.getBottom());
        chevron.lineTo(arrowArea.getTopRight());
        g.setColour(hot ? accent : kTextMuted);
        g.strokePath(chevron, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Left tag pill
        if (tag.isNotEmpty())
        {
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
            const int tagWidth = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), tag) + 12;
            const auto tagArea = area.removeFromLeft(tagWidth).withSizeKeepingCentre(tagWidth, 16).toFloat();
            g.setColour(accent.withAlpha(0.16f));
            g.fillRoundedRectangle(tagArea, 3.5f);
            g.setColour(accent.withAlpha(0.55f));
            g.drawRoundedRectangle(tagArea, 3.5f, 0.8f);
            g.setColour(accent.brighter(0.22f));
            g.drawText(tag, tagArea, juce::Justification::centred);
            area.removeFromLeft(8);
        }

        // Optional right-aligned category detail
        if (detail.isNotEmpty())
        {
            g.setFont(juce::Font(juce::FontOptions(11.0f)));
            g.setColour(kTextMuted);
            const int w = juce::jmin(area.getWidth() / 3,
                                     juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), detail) + 8);
            g.drawFittedText(detail, area.removeFromRight(w), juce::Justification::centredRight, 1, 0.8f);
            area.removeFromRight(4);
        }

        // Preset name
        g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        g.setColour(kTextMain);
        g.drawFittedText(name, area, juce::Justification::centredLeft, 1, 0.75f);
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        if (onClick)
            onClick();
    }

    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }

    std::function<void()> onClick;

private:
    juce::String tag { "FACTORY" };
    juce::String name;
    juce::String detail;
    juce::Colour accent { theme::kGold };
};
} // namespace nbundle

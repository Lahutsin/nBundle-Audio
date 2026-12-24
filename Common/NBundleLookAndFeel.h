#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>
#include <memory>
#include "NBundleTheme.h"

namespace nbundle
{
// Shared Flagship Obsidian & Champagne Gold LookAndFeel across all 27 nBundle Audio plugins.
class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        using namespace theme;
        setColour(juce::ResizableWindow::backgroundColourId, kBgObsidian);
        setColour(juce::TextButton::buttonColourId, kCtrlBg);
        setColour(juce::TextButton::buttonOnColourId, kGold);
        setColour(juce::TextButton::textColourOffId, kTextMain);
        setColour(juce::TextButton::textColourOnId, kBgObsidian);
        setColour(juce::PopupMenu::backgroundColourId, kCardBg);
        setColour(juce::PopupMenu::textColourId, kTextMain);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, kGold.withAlpha(0.22f));
        setColour(juce::PopupMenu::highlightedTextColourId, kGoldBright);
        setColour(juce::ComboBox::backgroundColourId, kCtrlBg);
        setColour(juce::ComboBox::textColourId, kTextMain);
        setColour(juce::ComboBox::outlineColourId, kCardBorder);
        setColour(juce::ComboBox::arrowColourId, kGold);
        setColour(juce::TextEditor::backgroundColourId, kSurfaceWell);
        setColour(juce::TextEditor::textColourId, kTextMain);
        setColour(juce::TextEditor::outlineColourId, kCardBorder);
        setColour(juce::TextEditor::focusedOutlineColourId, kGold);
        setColour(juce::TextEditor::highlightColourId, kGold.withAlpha(0.28f));
        setColour(juce::TooltipWindow::backgroundColourId, kCardTop);
        setColour(juce::TooltipWindow::textColourId, kTextMain);
        setColour(juce::TooltipWindow::outlineColourId, kGold.withAlpha(0.55f));
        setColour(juce::ScrollBar::thumbColourId, kBorderLight);
        setColour(juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider& slider) override
    {
        using namespace theme;
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(width), static_cast<float>(height)).reduced(2.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

        const auto accentHex = slider.getProperties().getWithDefault("accent", "eab354").toString();
        const auto accent = juce::Colour::fromString("ff" + accentHex);
        const bool bipolar = static_cast<bool>(slider.getProperties().getWithDefault("bipolar", false));
        const bool isHero = static_cast<bool>(slider.getProperties().getWithDefault("hero", false)) || radius >= 34.0f;
        const bool hot = slider.isEnabled() && slider.isMouseOverOrDragging();
        const float alpha = slider.isEnabled() ? 1.0f : 0.42f;

        const float arcRadius = radius - (isHero ? 4.0f : 2.5f);
        const float arcWidth = isHero ? 3.2f : 2.4f;

        // Subtle outer scale ticks for medium & hero knobs
        if (radius >= 21.0f)
        {
            const int tickCount = isHero ? 15 : 9;
            const float tickOuter = radius - 0.5f;
            const float tickInner = tickOuter - (isHero ? 3.2f : 2.0f);
            for (int i = 0; i < tickCount; ++i)
            {
                const float frac = static_cast<float>(i) / static_cast<float>(tickCount - 1);
                const float ta = rotaryStartAngle + frac * (rotaryEndAngle - rotaryStartAngle) - juce::MathConstants<float>::halfPi;
                const bool isCenter = bipolar && (i == tickCount / 2);
                const bool litTick = bipolar
                    ? ((sliderPos >= 0.5f && frac >= 0.5f && frac <= sliderPos) || (sliderPos < 0.5f && frac <= 0.5f && frac >= sliderPos))
                    : (frac <= sliderPos + 0.005f);
                g.setColour((isCenter ? kTextMain : (litTick ? accent : kTextDim)).withAlpha((isCenter ? 0.65f : (litTick ? 0.72f : 0.32f)) * alpha));
                g.drawLine(centre.x + std::cos(ta) * tickInner, centre.y + std::sin(ta) * tickInner,
                           centre.x + std::cos(ta) * tickOuter, centre.y + std::sin(ta) * tickOuter,
                           isCenter ? 1.3f : 0.9f);
            }
        }

        // Recessed background arc groove
        juce::Path bgArc;
        bgArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xff0b0d12).withMultipliedAlpha(alpha));
        g.strokePath(bgArc, juce::PathStrokeType(arcWidth + 1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(juce::Colour(0xff262d3b).withMultipliedAlpha(alpha));
        g.strokePath(bgArc, juce::PathStrokeType(arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // 2-pass glowing active value arc
        const float startA = bipolar ? (0.5f * (rotaryStartAngle + rotaryEndAngle)) : rotaryStartAngle;
        if (std::abs(angle - startA) > 0.01f)
        {
            juce::Path valArc;
            valArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                 std::min(startA, angle), std::max(startA, angle), true);
            const auto drawAccent = hot ? accent.brighter(0.18f) : accent;
            g.setColour(drawAccent.withAlpha((hot ? 0.30f : 0.18f) * alpha));
            g.strokePath(valArc, juce::PathStrokeType(arcWidth * 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(drawAccent.withMultipliedAlpha(alpha));
            g.strokePath(valArc, juce::PathStrokeType(arcWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Grounded ambient drop shadow
        const float knobR = std::max(8.0f, arcRadius - (isHero ? 5.5f : 4.2f));
        g.setColour(juce::Colours::black.withAlpha(0.45f * alpha));
        g.fillEllipse(centre.x - knobR, centre.y - knobR + 2.0f, knobR * 2.0f, knobR * 2.0f);

        // Outer metallic chamfer bezel
        juce::ColourGradient bezelGrad(juce::Colour(hot ? 0xff4c566b : 0xff3d4556), centre.x, centre.y - knobR,
                                       juce::Colour(0xff12151c), centre.x, centre.y + knobR, false);
        g.setGradientFill(bezelGrad);
        g.fillEllipse(centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f);

        // Inner sculpted brushed cap
        const float capR = std::max(6.0f, knobR - (isHero ? 2.2f : 1.5f));
        juce::ColourGradient bodyGrad(juce::Colour(hot ? 0xff313847 : 0xff292f3c), centre.x, centre.y - capR,
                                      juce::Colour(0xff131720), centre.x, centre.y + capR, false);
        g.setGradientFill(bodyGrad);
        g.fillEllipse(centre.x - capR, centre.y - capR, capR * 2.0f, capR * 2.0f);

        // Subtle inner specular ring
        g.setColour((hot ? accent.withAlpha(0.45f) : juce::Colours::white.withAlpha(0.10f)).withMultipliedAlpha(alpha));
        g.drawEllipse(centre.x - capR + 0.5f, centre.y - capR + 0.5f, (capR - 0.5f) * 2.0f, (capR - 0.5f) * 2.0f, 0.9f);

        // Crisp illuminated indicator line
        juce::Path pointer;
        pointer.startNewSubPath(0.0f, -capR * 0.24f);
        pointer.lineTo(0.0f, -capR + 2.2f);
        const auto ptrTransform = juce::AffineTransform::rotation(angle).translated(centre.x, centre.y);
        g.setColour(accent.withAlpha((hot ? 0.45f : 0.22f) * alpha));
        g.strokePath(pointer, juce::PathStrokeType(isHero ? 4.2f : 3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), ptrTransform);
        g.setColour((hot ? juce::Colours::white : kTextMain).withMultipliedAlpha(alpha));
        g.strokePath(pointer, juce::PathStrokeType(isHero ? 2.3f : 1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), ptrTransform);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float, float,
                          const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        using namespace theme;
        const auto accentHex = slider.getProperties().getWithDefault("accent", "eab354").toString();
        const auto accent = juce::Colour::fromString("ff" + accentHex);
        const bool isHoriz = (style == juce::Slider::LinearHorizontal || style == juce::Slider::LinearBar);
        const bool hot = slider.isEnabled() && slider.isMouseOverOrDragging();
        const float alpha = slider.isEnabled() ? 1.0f : 0.42f;

        if (isHoriz)
        {
            const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
            const float trackH = 4.0f;
            const auto track = juce::Rectangle<float>(static_cast<float>(x) + 4.0f, cy - trackH * 0.5f,
                                                      std::max(4.0f, static_cast<float>(width) - 8.0f), trackH);
            g.setColour(kSurfaceWell);
            g.fillRoundedRectangle(track, 2.0f);
            g.setColour(kCardBorder);
            g.drawRoundedRectangle(track, 2.0f, 0.7f);

            const float fillW = std::clamp(sliderPos - track.getX(), 0.0f, track.getWidth());
            g.setColour(accent.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(track.withWidth(fillW), 2.0f);

            const float thumbR = hot ? 6.5f : 5.5f;
            g.setColour(juce::Colours::black.withAlpha(0.45f));
            g.fillEllipse(sliderPos - thumbR, cy - thumbR + 1.0f, thumbR * 2.0f, thumbR * 2.0f);
            g.setColour(hot ? kTextMain : kCtrlBg.brighter(0.25f));
            g.fillEllipse(sliderPos - thumbR, cy - thumbR, thumbR * 2.0f, thumbR * 2.0f);
            g.setColour(accent.withMultipliedAlpha(alpha));
            g.drawEllipse(sliderPos - thumbR, cy - thumbR, thumbR * 2.0f, thumbR * 2.0f, 1.4f);
        }
        else
        {
            const float cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
            const float trackW = 4.0f;
            const auto track = juce::Rectangle<float>(cx - trackW * 0.5f, static_cast<float>(y) + 4.0f,
                                                      trackW, std::max(4.0f, static_cast<float>(height) - 8.0f));
            g.setColour(kSurfaceWell);
            g.fillRoundedRectangle(track, 2.0f);
            g.setColour(kCardBorder);
            g.drawRoundedRectangle(track, 2.0f, 0.7f);

            const float topY = std::clamp(sliderPos, track.getY(), track.getBottom());
            g.setColour(accent.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(track.getX(), topY, track.getWidth(), track.getBottom() - topY, 2.0f);

            const float thumbR = hot ? 6.5f : 5.5f;
            g.setColour(hot ? kTextMain : kCtrlBg.brighter(0.25f));
            g.fillEllipse(cx - thumbR, topY - thumbR, thumbR * 2.0f, thumbR * 2.0f);
            g.setColour(accent.withMultipliedAlpha(alpha));
            g.drawEllipse(cx - thumbR, topY - thumbR, thumbR * 2.0f, thumbR * 2.0f, 1.4f);
        }
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour&, bool isHighlighted, bool isDown) override
    {
        using namespace theme;
        const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const bool isOn = button.getToggleState();

        const auto accentHex = button.getProperties().getWithDefault("accent", "eab354").toString();
        const auto accent = juce::Colour::fromString("ff" + accentHex);
        const bool solidOn = static_cast<bool>(button.getProperties().getWithDefault("solidOn", false));

        juce::Colour topCol = kCtrlBg.brighter(0.06f);
        juce::Colour botCol = kCtrlBg.darker(0.06f);
        juce::Colour border = kCardBorder;

        if (isOn)
        {
            if (solidOn)
            {
                topCol = accent.brighter(0.10f);
                botCol = accent.darker(0.10f);
            }
            else
            {
                topCol = accent.withAlpha(0.26f);
                botCol = accent.withAlpha(0.14f);
            }
            border = accent.withAlpha(0.92f);
        }
        else if (isHighlighted)
        {
            topCol = kCtrlBg.brighter(0.18f);
            botCol = kCtrlBg.brighter(0.04f);
            border = kBorderLight;
        }

        if (isDown)
        {
            topCol = topCol.darker(0.14f);
            botCol = botCol.darker(0.14f);
        }

        g.setGradientFill(juce::ColourGradient(topCol, bounds.getX(), bounds.getY(),
                                               botCol, bounds.getX(), bounds.getBottom(), false));
        g.fillRoundedRectangle(bounds, 4.5f);

        // Subtle inner top specular hairline
        if (!isDown)
        {
            g.setColour(juce::Colours::white.withAlpha(isOn ? 0.14f : 0.05f));
            g.drawHorizontalLine(juce::roundToInt(bounds.getY() + 1.0f), bounds.getX() + 3.0f, bounds.getRight() - 3.0f);
        }

        g.setColour(border);
        g.drawRoundedRectangle(bounds, 4.5f, 1.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        using namespace theme;
        const bool isOn = button.getToggleState();
        const auto accentHex = button.getProperties().getWithDefault("accent", "eab354").toString();
        const auto accent = juce::Colour::fromString("ff" + accentHex);
        const bool solidOn = static_cast<bool>(button.getProperties().getWithDefault("solidOn", false));

        g.setFont(makeUiFont(10.5f, true));
        if (isOn)
            g.setColour(solidOn ? kBgObsidian : accent.brighter(0.18f));
        else
            g.setColour(button.isEnabled() ? kTextMain : kTextDim);

        g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(3, 1),
                         juce::Justification::centred, 1, 0.75f);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool isHighlighted, bool isDown) override
    {
        using namespace theme;
        drawButtonBackground(g, button, kCtrlBg, isHighlighted, isDown);

        const bool isOn = button.getToggleState();
        const bool isPower = static_cast<bool>(button.getProperties().getWithDefault("powerIcon", false));
        const auto accentHex = button.getProperties().getWithDefault("accent", "eab354").toString();
        const auto accent = juce::Colour::fromString("ff" + accentHex);
        const bool solidOn = static_cast<bool>(button.getProperties().getWithDefault("solidOn", false));

        if (isPower)
        {
            const auto c = button.getLocalBounds().toFloat().getCentre();
            const float r = std::min(button.getWidth(), button.getHeight()) * 0.28f;
            juce::Path arc;
            arc.addCentredArc(c.x, c.y, r, r, 0.0f, 0.55f, juce::MathConstants<float>::twoPi - 0.55f, true);
            const auto iconCol = isOn ? (solidOn ? kBgObsidian : accent) : kTextMuted;
            if (isOn && !solidOn)
            {
                g.setColour(accent.withAlpha(0.28f));
                g.strokePath(arc, juce::PathStrokeType(4.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setColour(iconCol);
            g.strokePath(arc, juce::PathStrokeType(1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.drawLine(c.x, c.y - r * 1.15f, c.x, c.y - r * 0.15f, 1.9f);
            return;
        }

        g.setFont(makeUiFont(10.0f, true));
        g.setColour(isOn ? (solidOn ? kBgObsidian : accent.brighter(0.18f)) : kTextMuted);
        g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(3, 1),
                         juce::Justification::centred, 1, 0.75f);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int, int, int, int, juce::ComboBox& box) override
    {
        using namespace theme;
        const auto r = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
        const bool hot = box.isEnabled() && (box.isMouseOver() || isButtonDown);

        g.setGradientFill(juce::ColourGradient(kSurfaceWell.brighter(hot ? 0.10f : 0.03f), r.getX(), r.getY(),
                                               kSurfaceWell.darker(0.10f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle(r, 4.5f);
        g.setColour(hot ? kGold.withAlpha(0.75f) : kCardBorder);
        g.drawRoundedRectangle(r, 4.5f, 1.0f);

        const float ax = static_cast<float>(width) - 12.0f;
        const float ay = static_cast<float>(height) * 0.5f;
        juce::Path chevron;
        chevron.startNewSubPath(ax - 3.5f, ay - 1.8f);
        chevron.lineTo(ax, ay + 2.2f);
        chevron.lineTo(ax + 3.5f, ay - 1.8f);
        g.setColour(hot ? kGoldBright : kTextMuted);
        g.strokePath(chevron, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds(6, 1, std::max(8, box.getWidth() - 22), std::max(8, box.getHeight() - 2));
        label.setFont(theme::makeUiFont(11.0f, true));
    }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override
    {
        using namespace theme;
        const auto r = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
        g.setColour(kCardBg);
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(kBorderLight);
        g.drawRoundedRectangle(r, 6.0f, 1.0f);
    }

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                           bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                           bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable* icon, const juce::Colour* textColourToUse) override
    {
        using namespace theme;
        if (isSeparator)
        {
            g.setColour(kCardBorder);
            g.drawHorizontalLine(area.getCentreY(), static_cast<float>(area.getX() + 8), static_cast<float>(area.getRight() - 8));
            return;
        }

        auto r = area.reduced(3, 1);
        if (isHighlighted && isActive)
        {
            g.setColour(kGold.withAlpha(0.18f));
            g.fillRoundedRectangle(r.toFloat(), 4.0f);
        }

        auto textArea = r.reduced(8, 0);
        if (isTicked)
        {
            const auto dot = textArea.removeFromLeft(12).toFloat().withSizeKeepingCentre(5.0f, 5.0f);
            g.setColour(kGold);
            g.fillEllipse(dot);
            textArea.removeFromLeft(4);
        }
        else if (icon != nullptr)
        {
            icon->drawWithin(g, textArea.removeFromLeft(16).toFloat(), juce::RectanglePlacement::centred, 1.0f);
            textArea.removeFromLeft(4);
        }

        if (hasSubMenu)
        {
            const auto arrow = textArea.removeFromRight(10).toFloat();
            juce::Path p;
            p.startNewSubPath(arrow.getX() + 2.0f, arrow.getCentreY() - 3.5f);
            p.lineTo(arrow.getX() + 6.0f, arrow.getCentreY());
            p.lineTo(arrow.getX() + 2.0f, arrow.getCentreY() + 3.5f);
            g.setColour(isHighlighted ? kGold : kTextMuted);
            g.strokePath(p, juce::PathStrokeType(1.3f));
        }

        g.setFont(makeUiFont(12.0f, isTicked));
        const auto col = textColourToUse != nullptr ? *textColourToUse
                       : (!isActive ? kTextDim : (isHighlighted ? kGoldBright : (isTicked ? kGold : kTextMain)));
        g.setColour(col);
        g.drawFittedText(text, textArea, juce::Justification::centredLeft, 1);

        if (shortcutKeyText.isNotEmpty())
        {
            g.setFont(makeMonoFont(10.5f));
            g.setColour(kTextMuted);
            g.drawText(shortcutKeyText, textArea, juce::Justification::centredRight);
        }
    }

    void drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                       bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                       bool isMouseOver, bool isMouseDown) override
    {
        using namespace theme;
        if (thumbSize <= 0)
            return;
        const auto col = isMouseDown ? kGold : (isMouseOver ? kBorderLight.brighter(0.2f) : kBorderLight.withAlpha(0.7f));
        g.setColour(col);
        if (isScrollbarVertical)
            g.fillRoundedRectangle(static_cast<float>(x) + 2.0f, static_cast<float>(thumbStartPosition) + 1.0f,
                                   std::max(2.0f, static_cast<float>(width) - 4.0f),
                                   std::max(12.0f, static_cast<float>(thumbSize) - 2.0f), 3.0f);
        else
            g.fillRoundedRectangle(static_cast<float>(thumbStartPosition) + 1.0f, static_cast<float>(y) + 2.0f,
                                   std::max(12.0f, static_cast<float>(thumbSize) - 2.0f),
                                   std::max(2.0f, static_cast<float>(height) - 4.0f), 3.0f);
    }

    void drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) override
    {
        using namespace theme;
        const auto r = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
        g.setColour(kCardTop.withAlpha(0.97f));
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(kGold.withAlpha(0.55f));
        g.drawRoundedRectangle(r, 5.0f, 1.0f);
        g.setColour(kTextMain);
        g.setFont(makeUiFont(11.5f));
        g.drawFittedText(text, juce::Rectangle<int>(6, 3, std::max(4, width - 12), std::max(4, height - 6)),
                         juce::Justification::centredLeft, 3);
    }
};

// Shared UI drawing helpers for consistent lit cards, tabular knob readouts, and vertical LED meters.
inline void drawCard(juce::Graphics& g, juce::Rectangle<int> area,
                     const juce::String& title = {},
                     juce::Colour topAccent = juce::Colour(0xff2c3340))
{
    using namespace theme;
    const auto f = area.toFloat();

    // Subtle vertical studio chassis lighting (activates kCardTop -> kCardBg)
    g.setGradientFill(juce::ColourGradient(kCardTop, f.getX(), f.getY(),
                                           kCardBg, f.getX(), f.getY() + std::min(72.0f, f.getHeight()), false));
    g.fillRoundedRectangle(f, 7.0f);

    // 1px inner top highlight edge
    g.setColour(kHighlightTop);
    g.drawHorizontalLine(area.getY() + 1, f.getX() + 7.0f, f.getRight() - 7.0f);

    // Hairline structural border
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(f.reduced(0.5f), 7.0f, 1.0f);

    if (topAccent != juce::Colour(0xff2c3340))
    {
        // Refined 2px accent indicator with soft bloom
        g.setColour(topAccent.withAlpha(0.22f));
        g.fillRoundedRectangle(f.getX() + 10.0f, f.getY() + 0.5f, std::max(0.0f, f.getWidth() - 20.0f), 4.0f, 1.5f);
        g.setColour(topAccent.withAlpha(0.90f));
        g.fillRoundedRectangle(f.getX() + 12.0f, f.getY() + 0.5f, std::max(0.0f, f.getWidth() - 24.0f), 2.0f, 1.0f);
    }

    if (title.isNotEmpty())
    {
        g.setFont(makeUiFont(10.0f, true));
        g.setColour(kTextMuted);
        g.drawText(title, area.getX() + 10, area.getY() + 7, area.getWidth() - 20, 15, juce::Justification::centredLeft);
    }
}

inline void drawKnobReadout(juce::Graphics& g, const juce::Slider& s,
                            const juce::String& label, const juce::String& valueText)
{
    using namespace theme;
    const auto r = s.getBounds();
    const bool hot = s.isEnabled() && s.isMouseOverOrDragging();

    g.setFont(makeUiFont(8.8f, true));
    g.setColour(hot ? kTextMain.withAlpha(0.9f) : kTextMuted);
    g.drawText(label, r.getX() - 16, r.getY() - 14, r.getWidth() + 32, 13, juce::Justification::centred);

    g.setFont(makeMonoFont(9.8f, hot));
    g.setColour(!s.isEnabled() ? kTextDim : (hot ? kGoldBright : kTextMain));
    g.drawText(valueText, r.getX() - 18, r.getBottom() + 1, r.getWidth() + 36, 14, juce::Justification::centred);
}

namespace detail
{
inline bool parseNumericInput(const juce::String& raw, const juce::Slider& s, double& outVal)
{
    auto t = raw.trim().toLowerCase();
    if (t.isEmpty())
        return false;

    const auto suffix = s.getTextValueSuffix().toLowerCase();
    const auto unitProp = s.getProperties().getWithDefault("unit", "").toString().toLowerCase();
    const bool isMsSlider = suffix.contains("ms") || unitProp == "ms";

    double mult = 1.0;
    if (t.endsWith("khz") || (t.endsWith("k") && s.getMaximum() >= 500.0))
    {
        mult = 1000.0;
        t = t.upToLastOccurrenceOf("k", false, false).trim();
    }
    else if (t.endsWith("ms"))
    {
        t = t.dropLastCharacters(2).trim();
    }
    else if (t.endsWith("s") && !t.endsWith("st") && isMsSlider && s.getMaximum() >= 100.0)
    {
        mult = 1000.0;
        t = t.dropLastCharacters(1).trim();
    }
    else if (t.endsWith("hz"))
    {
        t = t.dropLastCharacters(2).trim();
    }
    else if (t.endsWith("db"))
    {
        t = t.dropLastCharacters(2).trim();
    }
    else if (t.endsWith("%"))
    {
        t = t.dropLastCharacters(1).trim();
    }
    t = t.replaceCharacter(',', '.');
    const auto trimmed = t.retainCharacters("+-0123456789.");
    if (trimmed.isEmpty() || trimmed == "+" || trimmed == "-" || trimmed == ".")
        return false;
    outVal = trimmed.getDoubleValue() * mult;
    return std::isfinite(outVal);
}

class InlineSliderValueEditor final : public juce::TextEditor,
                                      private juce::TextEditor::Listener,
                                      private juce::ComponentListener
{
public:
    InlineSliderValueEditor(juce::Slider& targetSlider, juce::Component& parentComp,
                            std::function<void()> onDismissIn)
        : sliderRef(&targetSlider), parentRef(&parentComp), onDismiss(std::move(onDismissIn))
    {
        setFont(theme::makeMonoFont(11.0f, true));
        setColour(juce::TextEditor::backgroundColourId, theme::kSurfaceWell);
        setColour(juce::TextEditor::outlineColourId, theme::kGold);
        setColour(juce::TextEditor::focusedOutlineColourId, theme::kGoldBright);
        setColour(juce::TextEditor::textColourId, theme::kTextMain);
        setJustification(juce::Justification::centred);
        setSelectAllWhenFocused(true);
        setText(juce::String(targetSlider.getValue(), std::abs(targetSlider.getValue()) >= 100.0 ? 1 : 2), false);
        addListener(this);
        targetSlider.addComponentListener(this);
        parentComp.addComponentListener(this);

        const auto localInParent = parentComp.getLocalArea(&targetSlider, targetSlider.getLocalBounds());
        const int w = std::max(68, localInParent.getWidth() + 18);
        const int h = 22;
        int bx = localInParent.getCentreX() - w / 2;
        int by = localInParent.getCentreY() - h / 2;
        bx = juce::jlimit(4, std::max(4, parentComp.getWidth() - w - 4), bx);
        by = juce::jlimit(4, std::max(4, parentComp.getHeight() - h - 4), by);
        setBounds(bx, by, w, h);

        parentComp.addAndMakeVisible(this);
        grabKeyboardFocus();
    }

    ~InlineSliderValueEditor() override
    {
        removeListener(this);
        if (sliderRef != nullptr)
            sliderRef->removeComponentListener(this);
        if (parentRef != nullptr)
            parentRef->removeComponentListener(this);
        if (auto* p = getParentComponent())
            p->removeChildComponent(this);
    }

    void focusLost(FocusChangeType) override { commitAndDismiss(true); }

private:
    void componentBeingDeleted(juce::Component& c) override
    {
        if (&c == sliderRef.getComponent() || &c == parentRef.getComponent())
            commitAndDismiss(false);
    }

    void textEditorReturnKeyPressed(juce::TextEditor&) override { commitAndDismiss(true); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { commitAndDismiss(false); }

    void commitAndDismiss(bool commit)
    {
        if (dismissed)
            return;
        dismissed = true;
        if (commit && sliderRef != nullptr)
        {
            double val = 0.0;
            if (parseNumericInput(getText(), *sliderRef, val))
                sliderRef->setValue(juce::jlimit(sliderRef->getMinimum(), sliderRef->getMaximum(), val),
                                    juce::sendNotificationSync);
        }
        if (onDismiss)
        {
            auto cb = std::move(onDismiss);
            juce::MessageManager::callAsync([cb = std::move(cb)]() { cb(); });
        }
    }

    juce::Component::SafePointer<juce::Slider> sliderRef;
    juce::Component::SafePointer<juce::Component> parentRef;
    std::function<void()> onDismiss;
    bool dismissed { false };
};

// Lifetime-safe numeric right-click listener (detaches on slider destruction, owns active inline editor cleanly).
class RightClickNumericListener final : public juce::MouseListener,
                                        private juce::ComponentListener
{
public:
    static RightClickNumericListener& instance()
    {
        static RightClickNumericListener inst;
        return inst;
    }

    void attachTo(juce::Slider& s)
    {
        s.addMouseListener(this, false);
        s.addComponentListener(this);
    }

    void openEditorFor(juce::Slider& s)
    {
        if (!s.isEnabled())
            return;
        if (auto* top = s.getTopLevelComponent())
        {
            activeEditor.reset();
            activeEditor = std::make_unique<InlineSliderValueEditor>(s, *top, [this]() { activeEditor.reset(); });
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!e.mods.isRightButtonDown())
            return;
        if (auto* s = dynamic_cast<juce::Slider*>(e.eventComponent))
            openEditorFor(*s);
    }

private:
    void componentBeingDeleted(juce::Component& c) override
    {
        c.removeMouseListener(this);
        c.removeComponentListener(this);
    }

    std::unique_ptr<InlineSliderValueEditor> activeEditor;
};
} // namespace detail

inline void configureRotary(juce::Slider& s, const juce::String& accentHex, bool bipolar = false, double defaultVal = 0.0)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setDoubleClickReturnValue(true, defaultVal);
    s.getProperties().set("accent", accentHex);
    s.getProperties().set("bipolar", bipolar);
    if (!static_cast<bool>(s.getProperties().getWithDefault("nbTyped", false)))
    {
        s.getProperties().set("nbTyped", true);
        detail::RightClickNumericListener::instance().attachTo(s);
    }
}

inline juce::String fmtFreq(double hz)
{
    if (hz >= 1000.0)
        return juce::String(hz * 0.001, hz >= 10000.0 ? 1 : 2) + " kHz";
    return juce::String(static_cast<int>(std::round(hz))) + " Hz";
}

inline juce::String fmtDb(double db, bool showPlus = true)
{
    const juce::String prefix = (showPlus && db > 0.05) ? "+" : "";
    return prefix + juce::String(db, 1) + " dB";
}

inline juce::String fmtMs(double ms)
{
    if (ms >= 1000.0)
        return juce::String(ms * 0.001, 2) + " s";
    if (ms < 10.0)
        return juce::String(ms, 2) + " ms";
    return juce::String(static_cast<int>(std::round(ms))) + " ms";
}

inline juce::String fmtPct(double pct)
{
    return juce::String(static_cast<int>(std::round(pct))) + "%";
}

// Canonical user presets directory across the suite.
inline juce::File getCanonicalUserPresetsDir(const juce::String& pluginName)
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("nBundle Audio")
        .getChildFile(pluginName)
        .getChildFile("Presets");
}

// Persistent per-plugin UI scale storage (~/Library/Application Support/nBundle Audio/<plugin>/ui_scale.txt).
inline juce::File getUiScaleFile(const juce::String& pluginName)
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("nBundle Audio")
        .getChildFile(pluginName)
        .getChildFile("ui_scale.txt");
}

inline float loadSavedUiScale(const juce::String& pluginName, float defaultScale = 1.0f,
                              float minScale = 0.5f, float maxScale = 2.0f)
{
    const auto file = getUiScaleFile(pluginName);
    if (!file.existsAsFile())
        return defaultScale;
    const auto txt = file.loadFileAsString().trim();
    if (txt.isEmpty())
        return defaultScale;
    const float val = txt.getFloatValue();
    if (!std::isfinite(val) || val < minScale || val > maxScale)
        return defaultScale;
    return val;
}

inline void saveUiScale(const juce::String& pluginName, float scale)
{
    if (!std::isfinite(scale) || scale < 0.5f || scale > 2.0f)
        return;
    const auto file = getUiScaleFile(pluginName);
    file.getParentDirectory().createDirectory();
    file.replaceWithText(juce::String(scale, 3));
}

template <size_t N>
inline int nearestScaleIndex(float scale, const std::array<float, N>& scales) noexcept
{
    int best = 0;
    float bestDiff = std::abs(scale - scales[0]);
    for (size_t i = 1; i < N; ++i)
    {
        const float d = std::abs(scale - scales[i]);
        if (d < bestDiff)
        {
            bestDiff = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

// Flagship Stereo IN / GR / OUT vertical LED MeterBridge v2:
// - Perceptual IEC-like dB scale (-60..+3 dB, expanded top resolution)
// - 1.5s peak-hold pause before smooth 18 dB/s decay (IN, OUT, and GR)
// - Numeric peak readout pill at top (click anywhere to reset)
// - Zero-repaint optimization during silence & responsive bar widths
class MeterBridge : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    MeterBridge()
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTooltip("Stereo IN / GR / OUT meters (click to reset peak hold & clip)");
    }

    void resetPeaks()
    {
        peakInL = peakInR = peakOutL = peakOutR = -60.0f;
        holdInL = holdInR = holdOutL = holdOutR = 0.0f;
        peakGr = 0.0f;
        holdGr = 0.0f;
        maxOutPeakDb = -60.0f;
        clipped = false;
        wasIdle = false;
        repaint();
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        resetPeaks();
    }

    void setLevels(float inL, float inR, float outL, float outR, float grDb = 0.0f, bool showGrBar = true)
    {
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        const float dtSec = (lastUpdateMs > 0.0)
            ? static_cast<float>(std::clamp((nowMs - lastUpdateMs) * 0.001, 0.001, 0.25))
            : (1.0f / 30.0f);
        lastUpdateMs = nowMs;

        const float decayDb = 18.0f * dtSec;
        const float grDecay = 12.0f * dtSec;

        inDbL = inL; inDbR = inR;
        outDbL = outL; outDbR = outR;
        gr = std::max(0.0f, grDb);
        showGr = showGrBar;

        auto updatePeak = [dtSec, decayDb](float& pk, float& holdTimer, float cur)
        {
            if (cur >= pk)
            {
                pk = cur;
                holdTimer = 1.4f; // 1.4s peak hold pause
            }
            else if (holdTimer > 0.0f)
            {
                holdTimer = std::max(0.0f, holdTimer - dtSec);
            }
            else
            {
                pk = std::max(cur, pk - decayDb);
            }
        };
        updatePeak(peakInL, holdInL, inL);
        updatePeak(peakInR, holdInR, inR);
        updatePeak(peakOutL, holdOutL, outL);
        updatePeak(peakOutR, holdOutR, outR);

        if (gr >= peakGr)
        {
            peakGr = gr;
            holdGr = 1.2f;
        }
        else if (holdGr > 0.0f)
        {
            holdGr = std::max(0.0f, holdGr - dtSec);
        }
        else
        {
            peakGr = std::max(gr, peakGr - grDecay);
        }

        const float curMaxOut = std::max(outL, outR);
        if (curMaxOut > maxOutPeakDb)
            maxOutPeakDb = curMaxOut;
        if (curMaxOut >= -0.05f)
            clipped = true;

        const bool isIdle = !clipped
            && inDbL <= -59.5f && inDbR <= -59.5f
            && outDbL <= -59.5f && outDbR <= -59.5f
            && peakInL <= -59.5f && peakInR <= -59.5f
            && peakOutL <= -59.5f && peakOutR <= -59.5f
            && gr <= 0.05f && peakGr <= 0.05f;

        if (isIdle && wasIdle)
            return;
        wasIdle = isIdle;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        using namespace theme;
        const auto b = getLocalBounds().toFloat();

        g.setGradientFill(juce::ColourGradient(kCardTop, b.getX(), b.getY(),
                                               kCardBg, b.getX(), b.getY() + 40.0f, false));
        g.fillRoundedRectangle(b, 7.0f);
        g.setColour(clipped ? kRedAlert.withAlpha(0.85f) : kCardBorder);
        g.drawRoundedRectangle(b.reduced(0.5f), 7.0f, clipped ? 1.4f : 1.0f);

        // Top numeric max-OUT peak readout pill
        const auto pillRect = juce::Rectangle<float>(b.getX() + 5.0f, b.getY() + 4.0f,
                                                     std::max(16.0f, b.getWidth() - 10.0f), 14.0f);
        g.setColour(clipped ? kRedAlert.withAlpha(0.24f) : kSurfaceWell);
        g.fillRoundedRectangle(pillRect, 3.0f);
        g.setColour(clipped ? kRedAlert.withAlpha(0.85f) : kCardBorder);
        g.drawRoundedRectangle(pillRect, 3.0f, 0.8f);

        const juce::String peakTxt = (maxOutPeakDb <= -59.5f)
            ? "-inf"
            : ((maxOutPeakDb > 0.05f ? "+" : "") + juce::String(maxOutPeakDb, 1));
        g.setFont(makeMonoFont(8.8f, true));
        g.setColour(clipped ? kRedAlert.brighter(0.25f) : (maxOutPeakDb > -3.0f ? kGold : kTextMuted));
        g.drawFittedText(peakTxt, pillRect.toNearestInt(), juce::Justification::centred, 1);

        const float top = 22.0f;
        const float h = std::max(24.0f, b.getHeight() - 40.0f);
        const float padX = std::max(5.0f, b.getWidth() * 0.09f);
        const float innerW = std::max(24.0f, b.getWidth() - padX * 2.0f);

        if (showGr)
        {
            const float barW = std::clamp(innerW * 0.145f, 4.5f, 9.0f);
            const float grW  = std::clamp(innerW * 0.17f, 5.5f, 10.5f);
            const float gap  = 2.0f;
            const float inX  = b.getX() + padX;
            const float outX = b.getRight() - padX - (barW * 2.0f + gap);
            const float grX  = b.getCentreX() - grW * 0.5f;

            drawLevelBar(g, { inX, top, barW, h }, inDbL, peakInL);
            drawLevelBar(g, { inX + barW + gap, top, barW, h }, inDbR, peakInR);
            drawGrBar(g, { grX, top, grW, h }, gr, peakGr, 24.0f);
            drawLevelBar(g, { outX, top, barW, h }, outDbL, peakOutL);
            drawLevelBar(g, { outX + barW + gap, top, barW, h }, outDbR, peakOutR);

            g.setFont(makeUiFont(8.0f, true));
            g.setColour(kTextMuted);
            g.drawText("IN", juce::roundToInt(inX - 2.0f), static_cast<int>(b.getHeight()) - 15,
                       juce::roundToInt(barW * 2.0f + gap + 4.0f), 12, juce::Justification::centred);
            g.setColour(kAmber);
            g.drawText("GR", juce::roundToInt(grX - 5.0f), static_cast<int>(b.getHeight()) - 15,
                       juce::roundToInt(grW + 10.0f), 12, juce::Justification::centred);
            g.setColour(kTextMuted);
            g.drawText("OUT", juce::roundToInt(outX - 3.0f), static_cast<int>(b.getHeight()) - 15,
                       juce::roundToInt(barW * 2.0f + gap + 6.0f), 12, juce::Justification::centred);
        }
        else
        {
            const float barW = std::clamp(innerW * 0.18f, 5.0f, 11.0f);
            const float gap  = 2.0f;
            const float inX  = b.getX() + padX;
            const float outX = b.getRight() - padX - (barW * 2.0f + gap);

            drawLevelBar(g, { inX, top, barW, h }, inDbL, peakInL);
            drawLevelBar(g, { inX + barW + gap, top, barW, h }, inDbR, peakInR);
            drawLevelBar(g, { outX, top, barW, h }, outDbL, peakOutL);
            drawLevelBar(g, { outX + barW + gap, top, barW, h }, outDbR, peakOutR);

            // Subtle IEC dB scale ticks in center gutter when wide enough
            if (outX - (inX + barW * 2.0f + gap) >= 14.0f)
            {
                const float midX = b.getCentreX();
                g.setFont(makeMonoFont(7.0f));
                g.setColour(kTextDim.withAlpha(0.75f));
                for (float db : { 0.0f, -6.0f, -12.0f, -24.0f, -48.0f })
                {
                    const float norm = dbToNorm(db);
                    const float ty = top + h * (1.0f - norm);
                    g.drawText(juce::String(static_cast<int>(db)),
                               juce::roundToInt(midX - 10.0f), juce::roundToInt(ty - 4.0f),
                               20, 9, juce::Justification::centred);
                }
            }

            g.setFont(makeUiFont(8.0f, true));
            g.setColour(kTextMuted);
            g.drawText("IN", juce::roundToInt(inX - 2.0f), static_cast<int>(b.getHeight()) - 15,
                       juce::roundToInt(barW * 2.0f + gap + 4.0f), 12, juce::Justification::centred);
            g.drawText("OUT", juce::roundToInt(outX - 3.0f), static_cast<int>(b.getHeight()) - 15,
                       juce::roundToInt(barW * 2.0f + gap + 6.0f), 12, juce::Justification::centred);
        }
    }

private:
    // IEC-style perceptual dB mapping (-60..+3 dB, finer resolution near 0 dB)
    static float dbToNorm(float db) noexcept
    {
        const float clamped = std::clamp(db, -60.0f, 3.0f);
        if (clamped >= -18.0f)
            return 0.45f + ((clamped + 18.0f) / 21.0f) * 0.55f;
        return ((clamped + 60.0f) / 42.0f) * 0.45f;
    }

    static float normToDb(float norm) noexcept
    {
        const float n = std::clamp(norm, 0.0f, 1.0f);
        if (n >= 0.45f)
            return -18.0f + ((n - 0.45f) / 0.55f) * 21.0f;
        return -60.0f + (n / 0.45f) * 42.0f;
    }

    void drawLevelBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb) const
    {
        using namespace theme;
        constexpr int segs = 28;
        const float sh = r.getHeight() / static_cast<float>(segs);
        const float lvlNorm = dbToNorm(levelDb);
        const float pkNorm = dbToNorm(peakDb);
        const int pkSeg = (peakDb > -59.0f)
            ? std::clamp(static_cast<int>(std::floor(pkNorm * static_cast<float>(segs - 1))), 0, segs - 1)
            : -1;

        for (int i = 0; i < segs; ++i)
        {
            const float segNorm = static_cast<float>(i) / static_cast<float>(segs - 1);
            const float segDb = normToDb(segNorm);
            const float y = r.getBottom() - static_cast<float>(i + 1) * sh;
            juce::Colour col = kEmerald;
            if (segDb >= -0.5f) col = kRedAlert;
            else if (segDb >= -6.0f) col = kGold;
            const bool isPeakCap = (i == pkSeg);
            const bool lit = (levelDb > -59.5f && lvlNorm >= segNorm) || isPeakCap;
            g.setColour(isPeakCap ? col.brighter(0.25f) : (lit ? col : col.withAlpha(0.09f)));
            g.fillRoundedRectangle(r.getX(), y + 0.5f, r.getWidth(), std::max(1.0f, sh - 1.2f), 1.0f);
        }
    }

    void drawGrBar(juce::Graphics& g, juce::Rectangle<float> r, float grDb, float grPeakDb, float maxGr) const
    {
        using namespace theme;
        constexpr int segs = 28;
        const float sh = r.getHeight() / static_cast<float>(segs);
        const int lit = static_cast<int>(std::round(std::clamp(grDb / maxGr, 0.0f, 1.0f) * segs));
        const int pkIdx = (grPeakDb > 0.25f)
            ? std::clamp(static_cast<int>(std::round(std::clamp(grPeakDb / maxGr, 0.0f, 1.0f) * (segs - 1))), 0, segs - 1)
            : -1;
        for (int i = 0; i < segs; ++i)
        {
            const float y = r.getY() + static_cast<float>(i) * sh;
            const bool isPk = (i == pkIdx);
            g.setColour(isPk ? kGoldBright : (i < lit ? kAmber : kAmber.withAlpha(0.08f)));
            g.fillRoundedRectangle(r.getX(), y + 0.5f, r.getWidth(), std::max(1.0f, sh - 1.2f), 1.0f);
        }
    }

    float inDbL { -60.0f }, inDbR { -60.0f }, outDbL { -60.0f }, outDbR { -60.0f };
    float peakInL { -60.0f }, peakInR { -60.0f }, peakOutL { -60.0f }, peakOutR { -60.0f };
    float holdInL { 0.0f }, holdInR { 0.0f }, holdOutL { 0.0f }, holdOutR { 0.0f };
    float maxOutPeakDb { -60.0f };
    float gr { 0.0f }, peakGr { 0.0f }, holdGr { 0.0f };
    double lastUpdateMs { 0.0 };
    bool showGr { true };
    bool clipped { false };
    bool wasIdle { false };
};
} // namespace nbundle

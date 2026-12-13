#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "NBundleTheme.h"

namespace nbundle
{
// Shared Obsidian & Champagne Gold LookAndFeel matching nStrip / nEQ / nComp.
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
        setColour(juce::PopupMenu::highlightedBackgroundColourId, kGold.withAlpha(0.25f));
        setColour(juce::PopupMenu::highlightedTextColourId, kGold);
        setColour(juce::ComboBox::backgroundColourId, kCtrlBg);
        setColour(juce::ComboBox::textColourId, kTextMain);
        setColour(juce::ComboBox::outlineColourId, kCardBorder);
        setColour(juce::ComboBox::arrowColourId, kGold);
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
        const float arcRadius = radius - 2.0f;
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

        const auto accentHex = slider.getProperties().getWithDefault("accent", "eab354").toString();
        const auto accent = juce::Colour::fromString("ff" + accentHex);
        const bool bipolar = static_cast<bool>(slider.getProperties().getWithDefault("bipolar", false));
        const float alpha = slider.isEnabled() ? 1.0f : 0.42f;

        // Background track arc
        juce::Path bgArc;
        bgArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xff232936).withMultipliedAlpha(alpha));
        g.strokePath(bgArc, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Active value arc
        juce::Path valArc;
        const float startA = bipolar ? (0.5f * (rotaryStartAngle + rotaryEndAngle)) : rotaryStartAngle;
        if (std::abs(angle - startA) > 0.01f)
        {
            valArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                 std::min(startA, angle), std::max(startA, angle), true);
            g.setColour(accent.withMultipliedAlpha(alpha));
            g.strokePath(valArc, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Metallic dark knob body
        const float knobR = std::max(8.0f, radius - 6.0f);
        juce::ColourGradient bodyGrad(juce::Colour(0xff2a303d), centre.x, centre.y - knobR,
                                      juce::Colour(0xff13171f), centre.x, centre.y + knobR, false);
        g.setGradientFill(bodyGrad);
        g.fillEllipse(centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f);

        g.setColour(juce::Colour(0xff3a4252).withAlpha(0.75f * alpha));
        g.drawEllipse(centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f, 1.0f);

        // Crisp pointer line
        juce::Path pointer;
        pointer.startNewSubPath(0.0f, -knobR * 0.20f);
        pointer.lineTo(0.0f, -knobR + 2.2f);
        g.setColour(kTextMain.withMultipliedAlpha(alpha));
        g.strokePath(pointer, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                     juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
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

        juce::Colour fill = kCtrlBg;
        juce::Colour border = kCardBorder;

        if (isOn)
        {
            fill = solidOn ? accent : accent.withAlpha(0.20f);
            border = accent;
        }
        else if (isHighlighted)
        {
            fill = kCtrlBg.brighter(0.12f);
            border = kBorderLight;
        }

        if (isDown)
            fill = fill.darker(0.12f);

        g.setColour(fill);
        g.fillRoundedRectangle(bounds, 4.0f);
        g.setColour(border);
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        using namespace theme;
        const bool isOn = button.getToggleState();
        const auto accentHex = button.getProperties().getWithDefault("accent", "eab354").toString();
        const auto accent = juce::Colour::fromString("ff" + accentHex);
        const bool solidOn = static_cast<bool>(button.getProperties().getWithDefault("solidOn", false));

        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        if (isOn)
            g.setColour(solidOn ? kBgObsidian : accent.brighter(0.15f));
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
            g.setColour(isOn ? (solidOn ? kBgObsidian : accent) : kTextMuted);
            g.strokePath(arc, juce::PathStrokeType(1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.drawLine(c.x, c.y - r * 1.15f, c.x, c.y - r * 0.15f, 1.9f);
            return;
        }

        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(isOn ? (solidOn ? kBgObsidian : accent.brighter(0.15f)) : kTextMuted);
        g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(3, 1),
                         juce::Justification::centred, 1, 0.75f);
    }
};

// Shared UI drawing helpers for consistent cards, knob readouts, and vertical LED meters.
inline void drawCard(juce::Graphics& g, juce::Rectangle<int> area,
                     const juce::String& title = {},
                     juce::Colour topAccent = juce::Colour(0xff2c3340))
{
    using namespace theme;
    const auto f = area.toFloat();
    g.setColour(kCardBg);
    g.fillRoundedRectangle(f, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(f.reduced(0.5f), 7.0f, 1.0f);

    if (topAccent != juce::Colour(0xff2c3340))
    {
        g.setColour(topAccent);
        g.fillRoundedRectangle(f.getX() + 10.0f, f.getY(), f.getWidth() - 20.0f, 2.5f, 1.0f);
    }

    if (title.isNotEmpty())
    {
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(title, area.getX() + 10, area.getY() + 8, area.getWidth() - 20, 16, juce::Justification::centredLeft);
    }
}

inline void drawKnobReadout(juce::Graphics& g, const juce::Slider& s,
                            const juce::String& label, const juce::String& valueText)
{
    using namespace theme;
    const auto r = s.getBounds();
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText(label, r.getX() - 16, r.getY() - 14, r.getWidth() + 32, 13, juce::Justification::centred);

    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    g.setColour(s.isEnabled() ? kTextMain : kTextDim);
    g.drawText(valueText, r.getX() - 16, r.getBottom() + 1, r.getWidth() + 32, 14, juce::Justification::centred);
}

inline void configureRotary(juce::Slider& s, const juce::String& accentHex, bool bipolar = false, double defaultVal = 0.0)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setDoubleClickReturnValue(true, defaultVal);
    s.getProperties().set("accent", accentHex);
    s.getProperties().set("bipolar", bipolar);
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

// Reusable Stereo IN / GR / OUT vertical LED meter bridge.
class MeterBridge : public juce::Component
{
public:
    void setLevels(float inL, float inR, float outL, float outR, float grDb = 0.0f, bool showGrBar = true)
    {
        inDbL = inL; inDbR = inR;
        outDbL = outL; outDbR = outR;
        gr = grDb;
        showGr = showGrBar;
        peakInL  = (inL  > peakInL)  ? inL  : (peakInL  * 0.96f + inL  * 0.04f);
        peakInR  = (inR  > peakInR)  ? inR  : (peakInR  * 0.96f + inR  * 0.04f);
        peakOutL = (outL > peakOutL) ? outL : (peakOutL * 0.96f + outL * 0.04f);
        peakOutR = (outR > peakOutR) ? outR : (peakOutR * 0.96f + outR * 0.04f);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        using namespace theme;
        const auto b = getLocalBounds().toFloat();
        g.setColour(kCardBg);
        g.fillRoundedRectangle(b, 7.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(b.reduced(0.5f), 7.0f, 1.0f);

        const float top = 12.0f;
        const float h = b.getHeight() - 32.0f;

        if (showGr)
        {
            drawLevelBar(g, { 10.0f, top, 8.0f, h }, inDbL, peakInL);
            drawLevelBar(g, { 20.0f, top, 8.0f, h }, inDbR, peakInR);
            drawGrBar(g, { b.getCentreX() - 5.0f, top, 10.0f, h }, gr, 24.0f);
            drawLevelBar(g, { b.getWidth() - 28.0f, top, 8.0f, h }, outDbL, peakOutL);
            drawLevelBar(g, { b.getWidth() - 18.0f, top, 8.0f, h }, outDbR, peakOutR);

            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.setColour(kTextMuted);
            g.drawText("IN", 8, static_cast<int>(b.getHeight()) - 16, 22, 12, juce::Justification::centred);
            g.setColour(kAmber);
            g.drawText("GR", static_cast<int>(b.getCentreX()) - 11, static_cast<int>(b.getHeight()) - 16, 22, 12, juce::Justification::centred);
            g.setColour(kTextMuted);
            g.drawText("OUT", static_cast<int>(b.getWidth()) - 30, static_cast<int>(b.getHeight()) - 16, 24, 12, juce::Justification::centred);
        }
        else
        {
            drawLevelBar(g, { 12.0f, top, 10.0f, h }, inDbL, peakInL);
            drawLevelBar(g, { 24.0f, top, 10.0f, h }, inDbR, peakInR);
            drawLevelBar(g, { b.getWidth() - 34.0f, top, 10.0f, h }, outDbL, peakOutL);
            drawLevelBar(g, { b.getWidth() - 22.0f, top, 10.0f, h }, outDbR, peakOutR);

            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.setColour(kTextMuted);
            g.drawText("IN", 12, static_cast<int>(b.getHeight()) - 16, 22, 12, juce::Justification::centred);
            g.drawText("OUT", static_cast<int>(b.getWidth()) - 34, static_cast<int>(b.getHeight()) - 16, 22, 12, juce::Justification::centred);
        }
    }

private:
    void drawLevelBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb) const
    {
        using namespace theme;
        constexpr int segs = 24;
        const float sh = r.getHeight() / static_cast<float>(segs);
        for (int i = 0; i < segs; ++i)
        {
            const float segDb = -54.0f + (static_cast<float>(i) / static_cast<float>(segs - 1)) * 57.0f;
            const float y = r.getBottom() - static_cast<float>(i + 1) * sh;
            juce::Colour col = kEmerald;
            if (segDb >= -0.5f) col = kRedAlert;
            else if (segDb >= -6.0f) col = kGold;
            const bool lit = (levelDb >= segDb) || (std::abs(peakDb - segDb) < 2.2f && peakDb > -52.0f);
            g.setColour(lit ? col : col.withAlpha(0.10f));
            g.fillRoundedRectangle(r.getX(), y + 0.6f, r.getWidth(), std::max(1.0f, sh - 1.4f), 1.0f);
        }
    }

    void drawGrBar(juce::Graphics& g, juce::Rectangle<float> r, float grDb, float maxGr) const
    {
        using namespace theme;
        constexpr int segs = 24;
        const float sh = r.getHeight() / static_cast<float>(segs);
        const int lit = static_cast<int>(std::round(std::clamp(grDb / maxGr, 0.0f, 1.0f) * segs));
        for (int i = 0; i < segs; ++i)
        {
            const float y = r.getY() + static_cast<float>(i) * sh;
            g.setColour(i < lit ? kAmber : kAmber.withAlpha(0.08f));
            g.fillRoundedRectangle(r.getX(), y + 0.6f, r.getWidth(), std::max(1.0f, sh - 1.4f), 1.0f);
        }
    }

    float inDbL { -60.0f }, inDbR { -60.0f }, outDbL { -60.0f }, outDbR { -60.0f };
    float peakInL { -60.0f }, peakInR { -60.0f }, peakOutL { -60.0f }, peakOutR { -60.0f };
    float gr { 0.0f };
    bool showGr { true };
};
} // namespace nbundle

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

namespace detail
{
inline bool parseNumericInput(const juce::String& raw, const juce::Slider& s, double& outVal)
{
    auto t = raw.trim().toLowerCase();
    if (t.isEmpty())
        return false;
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
    else if (t.endsWith("s") && !t.endsWith("st") && s.getMaximum() >= 100.0)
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
                                      private juce::TextEditor::Listener
{
public:
    InlineSliderValueEditor(juce::Slider& targetSlider, juce::Component& parentComp)
        : sliderRef(&targetSlider)
    {
        setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        setColour(juce::TextEditor::backgroundColourId, theme::kSurfaceWell);
        setColour(juce::TextEditor::outlineColourId, theme::kGold);
        setColour(juce::TextEditor::focusedOutlineColourId, theme::kGold);
        setColour(juce::TextEditor::textColourId, theme::kTextMain);
        setJustification(juce::Justification::centred);
        setSelectAllWhenFocused(true);
        setText(juce::String(targetSlider.getValue(), std::abs(targetSlider.getValue()) >= 100.0 ? 1 : 2), false);
        addListener(this);

        const auto localInParent = parentComp.getLocalArea(&targetSlider, targetSlider.getLocalBounds());
        const int w = std::max(64, localInParent.getWidth() + 18);
        const int h = 22;
        int bx = localInParent.getCentreX() - w / 2;
        int by = localInParent.getCentreY() - h / 2;
        bx = juce::jlimit(4, std::max(4, parentComp.getWidth() - w - 4), bx);
        by = juce::jlimit(4, std::max(4, parentComp.getHeight() - h - 4), by);
        setBounds(bx, by, w, h);

        parentComp.addAndMakeVisible(this);
        grabKeyboardFocus();
    }

    ~InlineSliderValueEditor() override { removeListener(this); }

    void focusLost(FocusChangeType) override { commitAndDestroy(true); }

private:
    void textEditorReturnKeyPressed(juce::TextEditor&) override { commitAndDestroy(true); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { commitAndDestroy(false); }

    void commitAndDestroy(bool commit)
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
        juce::Component::SafePointer<InlineSliderValueEditor> self(this);
        juce::MessageManager::callAsync([self]() { delete self.getComponent(); });
    }

    juce::Component::SafePointer<juce::Slider> sliderRef;
    bool dismissed { false };
};

class RightClickNumericListener final : public juce::MouseListener
{
public:
    static RightClickNumericListener& instance()
    {
        static RightClickNumericListener inst;
        return inst;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!e.mods.isRightButtonDown())
            return;
        if (auto* s = dynamic_cast<juce::Slider*>(e.eventComponent))
        {
            if (!s->isEnabled())
                return;
            if (auto* top = s->getTopLevelComponent())
                new InlineSliderValueEditor(*s, *top); // self-deletes on Enter/Esc/FocusLost
        }
    }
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
        s.addMouseListener(&detail::RightClickNumericListener::instance(), false);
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

// Reusable Stereo IN / GR / OUT vertical LED meter bridge with time-based peak hold & click-to-reset.
class MeterBridge : public juce::Component
{
public:
    MeterBridge()
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void resetPeaks()
    {
        peakInL = peakInR = peakOutL = peakOutR = -60.0f;
        maxOutPeakDb = -60.0f;
        clipped = false;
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
        const float decayDb = 18.0f * dtSec; // steady 18 dB/sec peak-hold decay regardless of FPS

        inDbL = inL; inDbR = inR;
        outDbL = outL; outDbR = outR;
        gr = grDb;
        showGr = showGrBar;

        auto updatePeak = [decayDb](float& pk, float cur)
        {
            pk = (cur >= pk) ? cur : std::max(cur, pk - decayDb);
        };
        updatePeak(peakInL, inL);
        updatePeak(peakInR, inR);
        updatePeak(peakOutL, outL);
        updatePeak(peakOutR, outR);

        const float curMaxOut = std::max(outL, outR);
        if (curMaxOut > maxOutPeakDb)
            maxOutPeakDb = curMaxOut;
        if (curMaxOut >= -0.05f)
            clipped = true;

        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        using namespace theme;
        const auto b = getLocalBounds().toFloat();
        g.setColour(kCardBg);
        g.fillRoundedRectangle(b, 7.0f);
        g.setColour(clipped ? kRedAlert.withAlpha(0.85f) : kCardBorder);
        g.drawRoundedRectangle(b.reduced(0.5f), 7.0f, clipped ? 1.4f : 1.0f);

        const float top = 12.0f;
        const float h = b.getHeight() - 32.0f;

        if (clipped)
        {
            g.setColour(kRedAlert);
            g.fillRoundedRectangle(b.getWidth() - 28.0f, 3.5f, 20.0f, 5.0f, 2.0f);
        }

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
    float maxOutPeakDb { -60.0f };
    float gr { 0.0f };
    double lastUpdateMs { 0.0 };
    bool showGr { true };
    bool clipped { false };
};
} // namespace nbundle

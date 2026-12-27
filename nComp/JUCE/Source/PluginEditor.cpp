#include "PluginEditor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include "Parameters.h"
#include "NBundleLookAndFeel.h"

namespace
{
constexpr int kManualPresetItemId = 1;
constexpr int kFactoryPresetItemBase = 1000;
constexpr int kUserPresetItemBase = 2000;

struct Layout
{
    static constexpr int width = 1180;
    static constexpr int height = 532;

    static constexpr int toolbarX = 10;
    static constexpr int toolbarY = 8;
    static constexpr int toolbarW = width - 20;
    static constexpr int toolbarH = 40;
    static constexpr int toolbarBtnH = 24;

    static constexpr int bodyY = 58;
    static constexpr int bodyH = 360;

    // Column 1: Dual channel strips
    static constexpr int chPanelX = 10;
    static constexpr int chPanelW = 556;
    static constexpr int chPanelH = 174;
    static constexpr int topChPanelY = 60;
    static constexpr int botChPanelY = 242;

    static constexpr int knobSlotW = 86;
    static constexpr int knobSize = 48;
    static constexpr int chKnobStartX = chPanelX + 18;
    static constexpr int chKnobSpacing = 88;
    static constexpr int topKnobY = topChPanelY + 42;
    static constexpr int botKnobY = botChPanelY + 42;

    // Column 2: Topology & Tone
    static constexpr int tonePanelX = 574;
    static constexpr int tonePanelY = 60;
    static constexpr int tonePanelW = 186;
    static constexpr int tonePanelH = 356;

    // Column 3: OLED & Control
    static constexpr int ctrlPanelX = 768;
    static constexpr int ctrlPanelY = 60;
    static constexpr int ctrlPanelW = 212;
    static constexpr int ctrlPanelH = 356;

    // Column 4: Metering
    static constexpr int meterPanelX = 988;
    static constexpr int meterPanelY = 60;
    static constexpr int meterPanelW = 182;
    static constexpr int meterPanelH = 356;
};

constexpr float kLegendStartAngle = 140.0f * juce::MathConstants<float>::pi / 180.0f;
constexpr float kLegendEndAngle   = 400.0f * juce::MathConstants<float>::pi / 180.0f;
constexpr float kMeterStartAngle  = 218.0f * juce::MathConstants<float>::pi / 180.0f;
constexpr float kMeterEndAngle    = 322.0f * juce::MathConstants<float>::pi / 180.0f;

constexpr std::array<const char*, 3> kBipolarScale { "-24", "0", "+24" };
constexpr std::array<float, 3> kBipolarProps { 0.0f, 0.5f, 1.0f };
constexpr std::array<const char*, 5> kAttackScale { ".05", "1", "10", "80", "300" };
constexpr std::array<float, 5> kAttackProps { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
constexpr std::array<const char*, 5> kReleaseScale { "5", "60", "250", "1K", "4K" };
constexpr std::array<float, 5> kReleaseProps { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
constexpr std::array<const char*, 5> kThresholdScale { "-48", "-36", "-24", "-12", "0" };
constexpr std::array<float, 5> kThresholdProps { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
constexpr std::array<const char*, 5> kRatioScale { "1.1", "2", "4", "8", "20" };
constexpr std::array<float, 5> kRatioProps { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
constexpr std::array<const char*, 3> kKneeScale { "0", "12", "24" };
constexpr std::array<const char*, 3> kRangeScale { "0", "18", "MAX" };
constexpr std::array<const char*, 3> kDriveScale { "0", "50", "100" };
constexpr std::array<const char*, 3> kMixScale { "DRY", "50%", "WET" };

juce::Colour topologyAccentForIndex(int idx)
{
    switch (juce::jlimit(0, 6, idx))
    {
        case 0: return juce::Colour::fromRGB(162, 206, 232); // STD: Precision Ice Silver-Blue
        case 1: return juce::Colour::fromRGB(234, 174, 78);  // VCA: Champagne Gold
        case 2: return juce::Colour::fromRGB(242, 130, 62);  // FET: Ember Orange
        case 3: return juce::Colour::fromRGB(240, 198, 102); // OPT: Warm Optical Amber
        case 4: return juce::Colour::fromRGB(218, 146, 86);  // MU:  Vintage Copper
        case 5: return juce::Colour::fromRGB(232, 106, 78);  // TUB: Hot Triode Glow
        case 6: return juce::Colour::fromRGB(112, 224, 196); // TRN: Pure Mint-Cyan Mastering Glass
        default: return juce::Colour::fromRGB(234, 174, 78);
    }
}

juce::Font makeFont(float height, int styleFlags = juce::Font::plain)
{
    return juce::Font(juce::FontOptions(height, styleFlags));
}

juce::Point<float> pointOnCircle(juce::Point<float> centre, float angle, float radius)
{
    return { centre.x + std::cos(angle) * radius, centre.y + std::sin(angle) * radius };
}

void drawShadowedText(juce::Graphics& g,
                      const juce::String& text,
                      juce::Rectangle<float> area,
                      juce::Justification justification,
                      const juce::Font& font,
                      juce::Colour colour)
{
    g.setFont(font);
    g.setColour(juce::Colours::black.withAlpha(0.65f));
    g.drawFittedText(text, area.translated(0.0f, 1.0f).toNearestInt(), justification, 1);
    g.setColour(colour);
    g.drawFittedText(text, area.toNearestInt(), justification, 1);
}

void drawRecessedPanel(juce::Graphics& g, juce::Rectangle<float> area, float corner = 6.0f)
{
    // Drop shadow / outer recess
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillRoundedRectangle(area.expanded(0.5f).translated(0.0f, 1.0f), corner + 0.5f);

    // Subtle vertical obsidian card gradient (unified nBundle Audio theme)
    juce::ColourGradient grad(nbundle::theme::kCardTop, area.getX(), area.getY(),
                              nbundle::theme::kCardBg, area.getX(), area.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(area, corner);

    // Crisp hairline border
    g.setColour(nbundle::theme::kCardBorder);
    g.drawRoundedRectangle(area, corner, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.04f));
    g.drawRoundedRectangle(area.reduced(1.0f), juce::jmax(1.0f, corner - 1.0f), 1.0f);
}

void drawScrew(juce::Graphics& g, float cx, float cy, float r = 3.2f)
{
    auto bounds = juce::Rectangle<float>(r * 2.0f, r * 2.0f).withCentre({ cx, cy });
    juce::ColourGradient grad(juce::Colour::fromRGB(70, 76, 86), cx - r, cy - r,
                              juce::Colour::fromRGB(18, 20, 25), cx + r, cy + r, false);
    g.setGradientFill(grad);
    g.fillEllipse(bounds);
    g.setColour(juce::Colours::black.withAlpha(0.75f));
    g.drawEllipse(bounds, 0.8f);
    g.setColour(juce::Colour::fromRGB(14, 16, 20));
    g.drawLine(cx - r * 0.55f, cy - r * 0.55f, cx + r * 0.55f, cy + r * 0.55f, 1.0f);
}

float normaliseDisplayedKnobValue(const juce::Slider& slider)
{
    const auto paramId = slider.getProperties()["paramId"].toString();
    const auto value = static_cast<float>(slider.getValue());

    if (paramId == NComp::params::attack1 || paramId == NComp::params::attack2)
        return NComp::params::piecewiseNormalisedFromValue(NComp::params::kAttackLegendValues, value);
    if (paramId == NComp::params::release1 || paramId == NComp::params::release2)
        return NComp::params::piecewiseNormalisedFromValue(NComp::params::kReleaseLegendValues, value);
    if (paramId == NComp::params::ratio1 || paramId == NComp::params::ratio2)
        return NComp::params::piecewiseNormalisedFromValue(NComp::params::kRatioLegendValues, value);

    const auto minVal = static_cast<float>(slider.getMinimum());
    const auto maxVal = static_cast<float>(slider.getMaximum());
    if (maxVal <= minVal)
        return 0.0f;

    return juce::jlimit(0.0f, 1.0f, (value - minVal) / (maxVal - minVal));
}

juce::String formatKnobReadout(const juce::Slider& slider)
{
    const auto paramId = slider.getProperties()["paramId"].toString();
    const auto suffix = slider.getProperties()["suffix"].toString();
    const double v = slider.getValue();

    if (paramId == NComp::params::range && v >= 35.8)
        return "MAX";

    if (paramId == NComp::params::ratio1 || paramId == NComp::params::ratio2)
    {
        if (v >= 19.8)
            return "20:1";
        return juce::String(v, v < 10.0 ? 1 : 0) + ":1";
    }

    if (paramId == NComp::params::attack1 || paramId == NComp::params::attack2)
    {
        if (v < 1.0)
            return juce::String(v, 2) + " ms";
        if (v < 10.0)
            return juce::String(v, 1) + " ms";
        return juce::String(juce::roundToInt(v)) + " ms";
    }

    if (paramId == NComp::params::release1 || paramId == NComp::params::release2)
    {
        if (v >= 1000.0)
            return juce::String(v / 1000.0, 2) + " s";
        return juce::String(juce::roundToInt(v)) + " ms";
    }

    if (suffix == "%")
        return juce::String(juce::roundToInt(v)) + "%";

    if (suffix == "dB")
    {
        const double cleanV = std::abs(v) < 0.05 ? 0.0 : v;
        const bool isSigned = (paramId == NComp::params::input1 || paramId == NComp::params::input2
                            || paramId == NComp::params::output1 || paramId == NComp::params::output2);
        const juce::String prefix = (isSigned && cleanV > 0.05) ? "+" : "";
        return prefix + juce::String(cleanV, 1) + " dB";
    }

    return juce::String(v, 1) + (suffix.isNotEmpty() ? " " + suffix : "");
}

juce::String formatCompactValue(const juce::String& paramId, double v)
{
    if (paramId == NComp::params::sidechainHpf)
        return v <= 20.5 ? "OFF" : juce::String(juce::roundToInt(v)) + " Hz";
    if (paramId == NComp::params::sidechainLpf)
        return v >= 19950.0 ? "OFF" : juce::String(v / 1000.0, 1) + " kHz";
    if (paramId == NComp::params::sidechainFocusFreq)
        return v >= 1000.0 ? (juce::String(v / 1000.0, 1) + " kHz") : (juce::String(juce::roundToInt(v)) + " Hz");
    if (paramId == NComp::params::sidechainTilt || paramId == NComp::params::sidechainFocus)
    {
        const double cleanV = std::abs(v) < 0.05 ? 0.0 : v;
        return (cleanV > 0.05 ? "+" : "") + juce::String(cleanV, 1) + " dB";
    }
    if (paramId == NComp::params::lookahead)
        return v < 0.03 ? "OFF" : juce::String(v, 2) + " ms";
    return juce::String(juce::roundToInt(v)) + "%";
}

double parseSliderEntry(const juce::String& text, const juce::String& suffix, double fallbackValue, double minValue, double maxValue)
{
    auto cleaned = text.trim().replaceCharacter(',', '.');
    if (cleaned.equalsIgnoreCase("max"))
        return maxValue;
    if (cleaned.equalsIgnoreCase("off"))
        return minValue;

    const bool useThousands = suffix.equalsIgnoreCase("ms") && (cleaned.endsWithIgnoreCase("k") || cleaned.endsWithIgnoreCase("s"));
    const auto numericText = cleaned.retainCharacters("0123456789.-");
    if (numericText.isEmpty() || numericText == "-" || numericText == "." || numericText == "-.")
        return fallbackValue;

    double parsed = numericText.getDoubleValue();
    if (useThousands && !cleaned.endsWithIgnoreCase("ms"))
        parsed *= 1000.0;

    return juce::jlimit(minValue, maxValue, parsed);
}

template <size_t N>
void drawKnobTicks(juce::Graphics& g,
                   juce::Point<float> centre,
                   float radius,
                   const std::array<const char*, N>& labels,
                   const std::array<float, N>& props)
{
    const auto tickCol = juce::Colour::fromRGB(160, 166, 176).withAlpha(0.55f);
    const auto txtCol = juce::Colour::fromRGB(186, 190, 198).withAlpha(0.78f);

    for (size_t i = 0; i < N; ++i)
    {
        const float angle = kLegendStartAngle + props[i] * (kLegendEndAngle - kLegendStartAngle);
        const auto p1 = pointOnCircle(centre, angle, radius + 3.0f);
        const auto p2 = pointOnCircle(centre, angle, radius + 6.0f);
        g.setColour(tickCol);
        g.drawLine({ p1, p2 }, 1.0f);

        const auto lp = pointOnCircle(centre, angle, radius + 13.5f);
        auto rect = juce::Rectangle<float>(28.0f, 10.0f).withCentre(lp);
        g.setFont(makeFont(7.6f));
        g.setColour(txtCol);
        g.drawFittedText(labels[i], rect.toNearestInt(), juce::Justification::centred, 1);
    }
}

juce::Rectangle<float> knobCaptionRect(const juce::Slider& slider)
{
    const auto b = slider.getBounds().toFloat();
    return { b.getCentreX() - 40.0f, b.getBottom() + 9.0f, 80.0f, 24.0f };
}
} // namespace

//==============================================================================
// MeterNeedleComponent (Backlit Analog VU Meter)
//==============================================================================
void MeterNeedleComponent::setValue(float normalised, float fallSmoothing)
{
    const float clamped = juce::jlimit(0.0f, 1.0f, normalised);
    const float smoothing = clamped > value ? 0.52f : fallSmoothing;
    const float nextVal = value + (clamped - value) * smoothing;
    const float snapped = std::abs(clamped - nextVal) < 0.0006f ? clamped : nextVal;

    if (std::abs(value - snapped) > 0.0001f)
    {
        value = snapped;
        repaint();
    }
}

void MeterNeedleComponent::setPowerState(bool isOn)
{
    if (poweredOn != isOn)
    {
        poweredOn = isOn;
        repaint();
    }
}

void MeterNeedleComponent::setMeterMode(int modeIdx)
{
    if (meterMode != modeIdx)
    {
        meterMode = modeIdx;
        repaint();
    }
}

void MeterNeedleComponent::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    if (area.isEmpty())
        return;

    // Outer recessed bezel
    g.setColour(juce::Colour::fromRGB(11, 13, 17));
    g.fillRoundedRectangle(area, 5.0f);
    g.setColour(juce::Colour::fromRGB(64, 70, 80).withAlpha(0.45f));
    g.drawRoundedRectangle(area.reduced(0.5f), 5.0f, 1.0f);

    auto glass = area.reduced(5.0f);

    // Warm backlit analog VU dial (dims gracefully when bypassed)
    const auto topGlow = poweredOn ? juce::Colour::fromRGB(54, 44, 30) : juce::Colour::fromRGB(22, 24, 28);
    const auto centerGlow = poweredOn ? juce::Colour::fromRGB(38, 32, 24) : juce::Colour::fromRGB(16, 18, 22);
    const auto bottomDark = juce::Colour::fromRGB(14, 16, 20);
    juce::ColourGradient dialGrad(topGlow, glass.getCentreX(), glass.getY(),
                                  bottomDark, glass.getCentreX(), glass.getBottom(), false);
    dialGrad.addColour(0.45, centerGlow);
    g.setGradientFill(dialGrad);
    g.fillRoundedRectangle(glass, 3.0f);

    // Subtle warm radial lamp halo at top center
    if (poweredOn)
    {
        juce::ColourGradient lamp(juce::Colour::fromRGB(246, 188, 92).withAlpha(0.18f),
                                  glass.getCentreX(), glass.getY() + 8.0f,
                                  juce::Colours::transparentBlack,
                                  glass.getCentreX(), glass.getBottom(), true);
        g.setGradientFill(lamp);
        g.fillRoundedRectangle(glass, 3.0f);
    }

    const juce::Point<float> pivot { glass.getCentreX(), glass.getBottom() + 4.0f };
    const float arcRadius = juce::jmin(glass.getWidth() * 0.44f, glass.getHeight() * 0.72f);

    // Scale arc with amber normal zone & crimson red overload zone on right (convert math angle -> JUCE 12-o'clock angle with +pi/2)
    const float splitAngle = kMeterStartAngle + 0.68f * (kMeterEndAngle - kMeterStartAngle);
    const float halfPi = juce::MathConstants<float>::halfPi;
    juce::Path normalArc, redArc;
    normalArc.addCentredArc(pivot.x, pivot.y, arcRadius, arcRadius, 0.0f, kMeterStartAngle + halfPi, splitAngle + halfPi, true);
    redArc.addCentredArc(pivot.x, pivot.y, arcRadius, arcRadius, 0.0f, splitAngle + halfPi, kMeterEndAngle + halfPi, true);

    g.setColour(poweredOn ? juce::Colour::fromRGB(236, 212, 168).withAlpha(0.65f)
                          : juce::Colour::fromRGB(120, 126, 136).withAlpha(0.35f));
    g.strokePath(normalArc, juce::PathStrokeType(1.4f));
    g.setColour(poweredOn ? juce::Colour::fromRGB(224, 78, 58).withAlpha(0.88f)
                          : juce::Colour::fromRGB(120, 60, 56).withAlpha(0.35f));
    g.strokePath(redArc, juce::PathStrokeType(2.2f));

    static constexpr std::array<const char*, 7> grLabels { "0", "4", "8", "12", "16", "20", "24" };
    static constexpr std::array<const char*, 7> lvlLabels { "-48", "-36", "-24", "-18", "-12", "-6", "0" };
    const auto& labels = (meterMode == 0) ? grLabels : lvlLabels;

    for (size_t i = 0; i < 7; ++i)
    {
        const float prop = static_cast<float>(i) / 6.0f;
        const float ang = kMeterStartAngle + prop * (kMeterEndAngle - kMeterStartAngle);
        const bool isRed = prop >= 0.68f;
        const auto p1 = pointOnCircle(pivot, ang, arcRadius - 2.0f);
        const auto p2 = pointOnCircle(pivot, ang, arcRadius + 4.5f);
        g.setColour(isRed ? juce::Colour::fromRGB(232, 92, 72) : juce::Colour::fromRGB(236, 224, 198).withAlpha(0.85f));
        g.drawLine({ p1, p2 }, isRed ? 1.4f : 1.0f);

        const auto lp = pointOnCircle(pivot, ang, arcRadius + 12.0f);
        auto lr = juce::Rectangle<float>(24.0f, 10.0f).withCentre(lp);
        g.setFont(makeFont(7.0f, juce::Font::bold));
        g.drawFittedText(labels[i], lr.toNearestInt(), juce::Justification::centred, 1);
    }

    const juce::String caption = (meterMode == 0) ? "GAIN REDUCTION (dB)"
                               : (meterMode == 1 ? "INPUT LEVEL (dBFS)" : "OUTPUT LEVEL (dBFS)");
    // Placed in the upper backlit dial area so the resting needle never overlaps the caption
    drawShadowedText(g, caption,
                     { glass.getX() + 6.0f, glass.getY() + 7.0f, glass.getWidth() - 12.0f, 11.0f },
                     juce::Justification::centred, makeFont(6.8f, juce::Font::bold),
                     juce::Colour::fromRGB(232, 214, 178).withAlpha(poweredOn ? 0.78f : 0.35f));

    // Needle clipped inside glass
    {
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(glass.toNearestInt());

        const float angle = kMeterStartAngle + value * (kMeterEndAngle - kMeterStartAngle);
        const auto tip = pointOnCircle(pivot, angle, arcRadius + 4.0f);
        const auto tail = pointOnCircle(pivot, angle, 12.0f);

        // Cast shadow
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.drawLine({ tail.translated(1.5f, 2.0f), tip.translated(1.5f, 2.0f) }, 2.4f);

        // Tapered warm ivory/gold needle
        g.setColour(poweredOn ? juce::Colour::fromRGB(252, 238, 206) : juce::Colour::fromRGB(160, 165, 172));
        g.drawLine({ tail, tip }, 1.9f);

        // Pivot jewel housing
        auto cap = juce::Rectangle<float>(16.0f, 16.0f).withCentre({ glass.getCentreX(), glass.getBottom() + 2.0f });
        g.setColour(juce::Colour::fromRGB(18, 20, 24));
        g.fillEllipse(cap);
        g.setColour(juce::Colour::fromRGB(80, 86, 96));
        g.drawEllipse(cap, 1.0f);

        // Subtle curved glass reflection
        juce::ColourGradient sheen(juce::Colours::white.withAlpha(0.08f), glass.getX(), glass.getY(),
                                   juce::Colours::transparentWhite, glass.getX(), glass.getY() + glass.getHeight() * 0.38f, false);
        g.setGradientFill(sheen);
        g.fillRoundedRectangle(glass.withHeight(glass.getHeight() * 0.4f), 2.5f);
    }

    g.setColour(juce::Colours::black.withAlpha(0.85f));
    g.drawRoundedRectangle(glass, 3.0f, 1.0f);
}

//==============================================================================
// VerticalLedMeter (Stereo LED Peak Bargraphs)
//==============================================================================
void VerticalLedMeter::setLevel(float normL, float normR)
{
    const float cL = juce::jlimit(0.0f, 1.0f, normL);
    const float cR = juce::jlimit(0.0f, 1.0f, normR);

    levelL = cL > levelL ? cL : levelL * 0.84f + cL * 0.16f;
    levelR = cR > levelR ? cR : levelR * 0.84f + cR * 0.16f;
    peakL = cL > peakL ? cL : std::max(levelL, peakL - 0.008f);
    peakR = cR > peakR ? cR : std::max(levelR, peakR - 0.008f);
    repaint();
}

void VerticalLedMeter::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour::fromRGB(12, 14, 18));
    g.fillRoundedRectangle(b, 2.5f);
    g.setColour(juce::Colour::fromRGB(50, 56, 66).withAlpha(0.45f));
    g.drawRoundedRectangle(b, 2.5f, 0.8f);

    auto inner = b.reduced(2.0f);
    const float barW = (inner.getWidth() - 1.5f) * 0.5f;
    const int numSegs = 24;
    const float segGap = 1.5f;
    const float segH = (inner.getHeight() - segGap * (numSegs - 1)) / static_cast<float>(numSegs);

    auto drawBar = [&](float x, float lvl, float pk)
    {
        for (int s = 0; s < numSegs; ++s)
        {
            const float norm = static_cast<float>(s + 1) / static_cast<float>(numSegs);
            const float y = inner.getBottom() - static_cast<float>(s + 1) * segH - static_cast<float>(s) * segGap;
            const bool lit = (lvl >= norm - 0.02f);
            const bool isPeak = (std::abs(pk - norm) < (1.0f / static_cast<float>(numSegs)) && pk > 0.04f);

            juce::Colour col = juce::Colour::fromRGB(76, 198, 134);
            if (norm > 0.88f)
                col = juce::Colour::fromRGB(232, 74, 58);
            else if (norm > 0.70f)
                col = juce::Colour::fromRGB(238, 180, 68);

            g.setColour((lit || isPeak) ? col.withAlpha(lit ? 0.92f : 0.78f)
                                        : juce::Colour::fromRGB(30, 34, 42));
            g.fillRect(juce::Rectangle<float>(x, y, barW, std::max(1.2f, segH)));
        }
    };

    drawBar(inner.getX(), levelL, peakL);
    drawBar(inner.getX() + barW + 1.5f, levelR, peakR);
}

//==============================================================================
// OledTransferDisplay (Recessed Glass OLED: Live Transfer Curve / GR History)
//==============================================================================
OledTransferDisplay::OledTransferDisplay(NCompAudioProcessor& proc)
    : processor(proc)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTooltip("Click to toggle between Live Transfer Curve and Scrolling GR History.");
}

void OledTransferDisplay::setDisplayMode(bool showHistory)
{
    historyMode = showHistory;
    repaint();
}

void OledTransferDisplay::mouseDown(const juce::MouseEvent&)
{
    historyMode = !historyMode;
    repaint();
}

void OledTransferDisplay::paintTransferCurve(juce::Graphics& g, juce::Rectangle<float> plotArea)
{
    auto& state = processor.getState();
    auto getVal = [&](const char* id, double fb) -> double
    {
        if (auto* p = state.getRawParameterValue(id))
            return static_cast<double>(p->load());
        return fb;
    };

    const double thresh = getVal(NComp::params::threshold1, 0.0);
    const double ratio  = getVal(NComp::params::ratio1, 2.0);
    const double knee   = getVal(NComp::params::knee, 6.0);
    const double range  = getVal(NComp::params::range, 36.0);
    const int charIdx   = juce::roundToInt(getVal(NComp::params::character, 0.0));

    const int stage = juce::roundToInt(getVal(NComp::params::kTube.mode, 0.0));
    const double tubeTran = getVal(NComp::params::kTube.tran, 0.0);
    // Subtle grid (-48 to 0 dB)
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    for (int step = 1; step <= 3; ++step)
    {
        const float f = static_cast<float>(step) * 0.25f;
        g.drawHorizontalLine(juce::roundToInt(plotArea.getY() + plotArea.getHeight() * f), plotArea.getX(), plotArea.getRight());
        g.drawVerticalLine(juce::roundToInt(plotArea.getX() + plotArea.getWidth() * f), plotArea.getY(), plotArea.getBottom());
    }

    // 1:1 Unity reference line
    g.setColour(juce::Colours::white.withAlpha(0.14f));
    g.drawLine(plotArea.getBottomLeft().x, plotArea.getBottomLeft().y,
               plotArea.getTopRight().x, plotArea.getTopRight().y, 1.0f);

    // Threshold crosshair
    const float thrNorm = static_cast<float>(juce::jlimit(0.0, 1.0, (thresh + 48.0) / 48.0));
    const float thrX = plotArea.getX() + thrNorm * plotArea.getWidth();
    g.setColour(accentColour.withAlpha(0.28f));
    g.drawVerticalLine(juce::roundToInt(thrX), plotArea.getY(), plotArea.getBottom());

    // Transfer Curve Path
    juce::Path curve;
    juce::Path fillPath;
    const int numPts = 64;
    for (int i = 0; i <= numPts; ++i)
    {
        const float normX = static_cast<float>(i) / static_cast<float>(numPts);
        const double inDb = -48.0 + normX * 48.0;
        const double grDb = stage == nbundle::tube::line ? 0.0
            : NComp::NCompProcessor::evaluateStaticReductionDb(inDb, thresh, ratio, knee, range, charIdx,
                                                                stage == nbundle::tube::colour, tubeTran);
        const double outDb = juce::jlimit(-48.0, 0.0, inDb - grDb);
        const float normY = static_cast<float>((outDb + 48.0) / 48.0);

        const float px = plotArea.getX() + normX * plotArea.getWidth();
        const float py = plotArea.getBottom() - normY * plotArea.getHeight();
        if (i == 0)
        {
            curve.startNewSubPath(px, py);
            fillPath.startNewSubPath(px, plotArea.getBottom());
            fillPath.lineTo(px, py);
        }
        else
        {
            curve.lineTo(px, py);
            fillPath.lineTo(px, py);
        }
    }
    fillPath.lineTo(plotArea.getRight(), plotArea.getBottom());
    fillPath.closeSubPath();

    juce::ColourGradient fillGrad(accentColour.withAlpha(0.18f), plotArea.getX(), plotArea.getY(),
                                  accentColour.withAlpha(0.01f), plotArea.getX(), plotArea.getBottom(), false);
    g.setGradientFill(fillGrad);
    g.fillPath(fillPath);

    g.setColour(accentColour.withAlpha(0.95f));
    g.strokePath(curve, juce::PathStrokeType(1.75f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Live operating point dot
    const double liveInDb = juce::jlimit(-48.0, 0.0, static_cast<double>(processor.getTransferInputDb().load()));
    const double liveGrDb = juce::jlimit(0.0, 36.0, static_cast<double>(processor.getTransferReductionDb().load()));
    const double liveOutDb = juce::jlimit(-48.0, 0.0, liveInDb - liveGrDb);
    if (liveInDb > -47.5)
    {
        const float dotX = plotArea.getX() + static_cast<float>((liveInDb + 48.0) / 48.0) * plotArea.getWidth();
        const float dotY = plotArea.getBottom() - static_cast<float>((liveOutDb + 48.0) / 48.0) * plotArea.getHeight();
        g.setColour(accentColour.withAlpha(0.32f));
        g.fillEllipse(dotX - 6.0f, dotY - 6.0f, 12.0f, 12.0f);
        g.setColour(juce::Colours::white);
        g.fillEllipse(dotX - 2.6f, dotY - 2.6f, 5.2f, 5.2f);
    }
}

void OledTransferDisplay::paintHistoryGraph(juce::Graphics& g, juce::Rectangle<float> plotArea)
{
    processor.getDsp().copyHistory(grHistory, inHistory, historyWritePos);

    // Horizontal grid lines (0, 6, 12, 18 dB GR)
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    for (int step = 1; step <= 3; ++step)
    {
        const float y = plotArea.getY() + plotArea.getHeight() * (static_cast<float>(step) * 0.25f);
        g.drawHorizontalLine(juce::roundToInt(y), plotArea.getX(), plotArea.getRight());
    }

    constexpr int N = NComp::NCompProcessor::kHistorySize;
    juce::Path inPath, grPath, grFill;

    for (int i = 0; i < N; ++i)
    {
        const int idx = (historyWritePos + i) % N;
        const float x = plotArea.getX() + (static_cast<float>(i) / static_cast<float>(N - 1)) * plotArea.getWidth();

        const float inNorm = juce::jlimit(0.0f, 1.0f, (inHistory[static_cast<size_t>(idx)] + 48.0f) / 48.0f);
        const float inY = plotArea.getBottom() - inNorm * plotArea.getHeight();

        const float grNorm = juce::jlimit(0.0f, 1.0f, grHistory[static_cast<size_t>(idx)] / 24.0f);
        const float grY = plotArea.getY() + grNorm * plotArea.getHeight();

        if (i == 0)
        {
            inPath.startNewSubPath(x, plotArea.getBottom());
            inPath.lineTo(x, inY);
            grPath.startNewSubPath(x, grY);
            grFill.startNewSubPath(x, plotArea.getY());
            grFill.lineTo(x, grY);
        }
        else
        {
            inPath.lineTo(x, inY);
            grPath.lineTo(x, grY);
            grFill.lineTo(x, grY);
        }
    }

    inPath.lineTo(plotArea.getRight(), plotArea.getBottom());
    inPath.closeSubPath();
    grFill.lineTo(plotArea.getRight(), plotArea.getY());
    grFill.closeSubPath();

    // Subtle input silhouette
    g.setColour(juce::Colour::fromRGB(140, 165, 195).withAlpha(0.16f));
    g.fillPath(inPath);

    // GR trace from top downward
    g.setColour(accentColour.withAlpha(0.24f));
    g.fillPath(grFill);
    g.setColour(accentColour);
    g.strokePath(grPath, juce::PathStrokeType(1.6f));
}

void OledTransferDisplay::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Deep recessed OLED glass frame
    g.setColour(juce::Colour::fromRGB(8, 10, 14));
    g.fillRoundedRectangle(bounds, 5.0f);
    g.setColour(juce::Colour::fromRGB(58, 64, 76).withAlpha(0.55f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, 1.0f);

    auto inner = bounds.reduced(4.0f);
    auto footer = inner.removeFromBottom(16.0f);
    auto plotArea = inner.reduced(2.0f, 2.0f);

    if (historyMode)
        paintHistoryGraph(g, plotArea);
    else
        paintTransferCurve(g, plotArea);

    // Mode pill in top-left corner
    auto badge = juce::Rectangle<float>(plotArea.getX() + 2.0f, plotArea.getY() + 1.0f, 44.0f, 12.0f);
    g.setColour(juce::Colour::fromRGB(22, 26, 34).withAlpha(0.88f));
    g.fillRoundedRectangle(badge, 2.5f);
    g.setColour(accentColour.withAlpha(0.65f));
    g.drawRoundedRectangle(badge, 2.5f, 0.75f);
    g.setFont(makeFont(7.2f, juce::Font::bold));
    g.setColour(accentColour);
    g.drawFittedText(historyMode ? "HIST" : "CURVE", badge.toNearestInt(), juce::Justification::centred, 1);

    // Digital telemetry bar at bottom of OLED
    g.setColour(juce::Colour::fromRGB(16, 19, 25));
    g.fillRoundedRectangle(footer, 2.5f);

    const float inDb  = processor.getTransferInputDb().load();
    const float outDb = processor.getTransferOutputDb().load();
    const float grDb  = processor.getTransferReductionDb().load();

    auto fmtDb = [](float v) -> juce::String
    {
        return v <= -59.5f ? "-inf" : juce::String(v, 1);
    };

    const float thirdW = footer.getWidth() / 3.0f;
    g.setFont(makeFont(8.0f, juce::Font::bold));
    g.setColour(juce::Colour::fromRGB(180, 188, 198));
    g.drawFittedText("IN " + fmtDb(inDb),
                     juce::Rectangle<float>(footer.getX(), footer.getY(), thirdW, footer.getHeight()).toNearestInt(),
                     juce::Justification::centred, 1);
    g.drawFittedText("OUT " + fmtDb(outDb),
                     juce::Rectangle<float>(footer.getX() + thirdW, footer.getY(), thirdW, footer.getHeight()).toNearestInt(),
                     juce::Justification::centred, 1);
    g.setColour(grDb > 0.1f ? accentColour : juce::Colour::fromRGB(180, 188, 198));
    g.drawFittedText("GR " + juce::String(grDb, 1),
                     juce::Rectangle<float>(footer.getX() + thirdW * 2.0f, footer.getY(), thirdW, footer.getHeight()).toNearestInt(),
                     juce::Justification::centred, 1);
}

//==============================================================================
// NCompLookAndFeel (Machined 3D Knobs, Sleek Sliders, Premium Controls)
//==============================================================================
NCompLookAndFeel::NCompLookAndFeel()
{
    setColour(juce::Slider::thumbColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxTextColourId, juce::Colours::white);
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour::fromRGB(22, 25, 31));
    setColour(juce::PopupMenu::textColourId, juce::Colour::fromRGB(234, 232, 226));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour::fromRGB(234, 174, 78));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour::fromRGB(18, 16, 14));
}

void NCompLookAndFeel::drawRotarySlider(juce::Graphics& g,
                                        int x,
                                        int y,
                                        int width,
                                        int height,
                                        float /*sliderPos*/,
                                        float rotaryStartAngle,
                                        float rotaryEndAngle,
                                        juce::Slider& slider)
{
    const float prop = normaliseDisplayedKnobValue(slider);
    const float angle = rotaryStartAngle + prop * (rotaryEndAngle - rotaryStartAngle);
    auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                         static_cast<float>(width), static_cast<float>(height)).reduced(3.0f);
    if (bounds.isEmpty())
        return;

    const auto centre = bounds.getCentre();
    const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;

    // 1. Value Arc Track (background + illuminated active ring; convert math angle -> JUCE 12-o'clock angle with +pi/2)
    const float halfPi = juce::MathConstants<float>::halfPi;
    const float arcR = radius + 0.5f;
    juce::Path bgArc;
    bgArc.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, rotaryStartAngle + halfPi, rotaryEndAngle + halfPi, true);
    g.setColour(juce::Colour::fromRGB(14, 16, 20));
    g.strokePath(bgArc, juce::PathStrokeType(2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto paramId = slider.getProperties()["paramId"].toString();
    const bool isBipolar = (paramId == NComp::params::input1 || paramId == NComp::params::input2
                         || paramId == NComp::params::output1 || paramId == NComp::params::output2);
    const float arcStart = isBipolar ? (rotaryStartAngle + 0.5f * (rotaryEndAngle - rotaryStartAngle)) : rotaryStartAngle;

    if (std::abs(angle - arcStart) > 0.01f)
    {
        juce::Path valArc;
        valArc.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f,
                             std::min(arcStart, angle) + halfPi, std::max(arcStart, angle) + halfPi, true);
        g.setColour(accentColour.withAlpha(0.28f));
        g.strokePath(valArc, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(accentColour);
        g.strokePath(valArc, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 2. Soft cast shadow under machined body
    auto knobRect = juce::Rectangle<float>(radius * 1.72f, radius * 1.72f).withCentre(centre);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(knobRect.translated(0.0f, 2.5f).expanded(1.0f));

    // 3. Outer anodized knurled skirt
    juce::ColourGradient skirtGrad(juce::Colour::fromRGB(64, 70, 80), knobRect.getX(), knobRect.getY(),
                                   juce::Colour::fromRGB(18, 21, 26), knobRect.getX(), knobRect.getBottom(), false);
    g.setGradientFill(skirtGrad);
    g.fillEllipse(knobRect);
    g.setColour(juce::Colour::fromRGB(8, 10, 13));
    g.drawEllipse(knobRect, 1.0f);

    // 4. Inner chamfered aluminum top cap
    auto capRect = knobRect.reduced(3.2f);
    juce::ColourGradient capGrad(juce::Colour::fromRGB(46, 51, 60), capRect.getX(), capRect.getY(),
                                 juce::Colour::fromRGB(24, 27, 33), capRect.getX(), capRect.getBottom(), false);
    g.setGradientFill(capGrad);
    g.fillEllipse(capRect);
    g.setColour(juce::Colours::white.withAlpha(0.11f));
    g.drawEllipse(capRect, 0.9f);

    // 5. High-contrast machined pointer indicator
    const auto pStart = pointOnCircle(centre, angle, radius * 0.22f);
    const auto pEnd   = pointOnCircle(centre, angle, radius * 0.72f);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawLine({ pStart.translated(0.0f, 0.8f), pEnd.translated(0.0f, 0.8f) }, 2.6f);
    g.setColour(slider.isMouseOverOrDragging() ? accentColour.brighter(0.25f) : juce::Colour::fromRGB(246, 242, 234));
    g.drawLine({ pStart, pEnd }, 2.1f);
}

void NCompLookAndFeel::drawLinearSlider(juce::Graphics& g,
                                        int x, int y, int width, int height,
                                        float sliderPos,
                                        float /*minSliderPos*/, float /*maxSliderPos*/,
                                        juce::Slider::SliderStyle,
                                        juce::Slider& slider)
{
    const float trackY = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
    const float trackH = 3.5f;
    auto trackRect = juce::Rectangle<float>(static_cast<float>(x) + 2.0f, trackY - trackH * 0.5f,
                                            static_cast<float>(width) - 4.0f, trackH);

    g.setColour(juce::Colour::fromRGB(14, 16, 20));
    g.fillRoundedRectangle(trackRect, 1.75f);

    const bool bipolar = (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0);
    const float originX = bipolar ? trackRect.getCentreX() : trackRect.getX();
    const float clampedPos = juce::jlimit(trackRect.getX(), trackRect.getRight(), sliderPos);
    auto activeRect = juce::Rectangle<float>(std::min(originX, clampedPos), trackRect.getY(),
                                             std::abs(clampedPos - originX), trackH);
    g.setColour(accentColour);
    g.fillRoundedRectangle(activeRect, 1.75f);

    // Precision thumb pill
    auto thumb = juce::Rectangle<float>(8.0f, 8.0f).withCentre({ clampedPos, trackY });
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(thumb.translated(0.0f, 1.0f));
    g.setColour(juce::Colour::fromRGB(244, 240, 232));
    g.fillEllipse(thumb);
    g.setColour(juce::Colour::fromRGB(20, 22, 26));
    g.drawEllipse(thumb, 0.8f);
}

void NCompLookAndFeel::drawButtonBackground(juce::Graphics& g,
                                            juce::Button& button,
                                            const juce::Colour& /*backgroundColour*/,
                                            bool shouldDrawButtonAsHighlighted,
                                            bool shouldDrawButtonAsDown)
{
    auto bounds = button.getLocalBounds().toFloat().reduced(0.6f);
    if (bounds.isEmpty())
        return;

    const bool active = button.getToggleState();
    const float hover = shouldDrawButtonAsDown ? 0.16f : (shouldDrawButtonAsHighlighted ? 0.08f : 0.0f);

    juce::Colour topCol = active ? accentColour.brighter(0.12f) : juce::Colour::fromRGB(44, 49, 58);
    juce::Colour botCol = active ? accentColour.darker(0.12f)   : juce::Colour::fromRGB(30, 34, 41);
    topCol = topCol.interpolatedWith(juce::Colours::white, hover);
    botCol = botCol.interpolatedWith(juce::Colours::white, hover * 0.6f);

    juce::ColourGradient grad(topCol, bounds.getX(), bounds.getY(), botCol, bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(bounds, 4.0f);

    g.setColour(juce::Colour::fromRGB(10, 12, 16));
    g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
}

void NCompLookAndFeel::drawButtonText(juce::Graphics& g,
                                      juce::TextButton& button,
                                      bool, bool)
{
    const bool active = button.getToggleState();
    g.setFont(getTextButtonFont(button, button.getHeight()));
    g.setColour((active ? juce::Colour::fromRGB(20, 18, 15) : juce::Colour::fromRGB(234, 232, 226))
                    .withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.42f));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(3, 0), juce::Justification::centred, 1);
}

juce::Font NCompLookAndFeel::getTextButtonFont(juce::TextButton& button, int buttonHeight)
{
    const auto t = button.getButtonText();
    if (t == "<" || t == ">")
        return makeFont(static_cast<float>(buttonHeight) * 0.58f, juce::Font::bold);
    return makeFont(juce::jmin(10.0f, static_cast<float>(buttonHeight) * 0.44f), juce::Font::bold);
}

void NCompLookAndFeel::drawComboBox(juce::Graphics& g,
                                    int width, int height,
                                    bool, int buttonX, int buttonY, int buttonW, int buttonH,
                                    juce::ComboBox& box)
{
    auto bounds = juce::Rectangle<float>(static_cast<float>(width), static_cast<float>(height)).reduced(0.6f);
    juce::ColourGradient grad(juce::Colour::fromRGB(24, 27, 33), bounds.getX(), bounds.getY(),
                              juce::Colour::fromRGB(16, 19, 24), bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(bounds, 4.0f);

    g.setColour(box.isPopupActive() ? accentColour.withAlpha(0.75f) : juce::Colour::fromRGB(10, 12, 16));
    g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

    auto arrowArea = juce::Rectangle<float>(static_cast<float>(buttonX), static_cast<float>(buttonY),
                                            static_cast<float>(buttonW), static_cast<float>(buttonH)).reduced(7.0f, 8.5f);
    juce::Path arrow;
    arrow.startNewSubPath(arrowArea.getX(), arrowArea.getY());
    arrow.lineTo(arrowArea.getRight(), arrowArea.getY());
    arrow.lineTo(arrowArea.getCentreX(), arrowArea.getBottom());
    arrow.closeSubPath();

    g.setColour(accentColour);
    g.fillPath(arrow);
}

juce::Font NCompLookAndFeel::getComboBoxFont(juce::ComboBox&)
{
    return makeFont(11.2f, juce::Font::bold);
}

void NCompLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    const int arrowW = box.getHeight() + 6;
    label.setBounds(10, 1, juce::jmax(0, box.getWidth() - arrowW - 8), box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
    label.setJustificationType(juce::Justification::centredLeft);
}

//==============================================================================
// NCompButton (Hardware Toggle, Mode Switch, Power, Topology Selector)
//==============================================================================
NCompButton::NCompButton(const juce::String& name, Style buttonStyle, juce::String buttonPrimaryText, juce::String buttonSecondaryText)
    : juce::Button(name),
      style(buttonStyle),
      primaryText(std::move(buttonPrimaryText)),
      secondaryText(std::move(buttonSecondaryText))
{
    setClickingTogglesState(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void NCompButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    auto bounds = getLocalBounds().toFloat().reduced(0.6f);
    if (bounds.isEmpty())
        return;

    const bool active = getToggleState();
    const float hover = shouldDrawButtonAsDown ? 0.16f : (shouldDrawButtonAsHighlighted ? 0.08f : 0.0f);
    const auto accent = hasCustomAccent ? customAccent : juce::Colour::fromRGB(234, 174, 78);
    const auto border = juce::Colour::fromRGB(10, 12, 16);
    const auto textOff = juce::Colour::fromRGB(214, 218, 224);
    const auto textOn = juce::Colour::fromRGB(18, 16, 14);

    auto drawBody = [&](juce::Rectangle<float> area, float corner, bool lit)
    {
        auto top = (lit ? accent.brighter(0.10f) : juce::Colour::fromRGB(44, 49, 58)).interpolatedWith(juce::Colours::white, hover);
        auto bot = (lit ? accent.darker(0.14f) : juce::Colour::fromRGB(28, 32, 38)).interpolatedWith(juce::Colours::white, hover * 0.5f);
        juce::ColourGradient grad(top, area.getX(), area.getY(), bot, area.getX(), area.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(area, corner);
        g.setColour(border);
        g.drawRoundedRectangle(area, corner, 1.0f);
    };

    switch (style)
    {
        case Style::toggle:
        {
            drawBody(bounds, 4.0f, active);
            auto content = bounds.reduced(5.0f, 3.0f);
            auto led = content.removeFromRight(5.0f).withSizeKeepingCentre(3.5f, 11.0f);
            g.setColour(active ? juce::Colour::fromRGB(24, 20, 14) : juce::Colour::fromRGB(80, 86, 96));
            g.fillRoundedRectangle(led, 1.5f);

            g.setColour(active ? textOn : textOff);
            g.setFont(makeFont(primaryText.length() > 5 ? 8.8f : 9.8f, juce::Font::bold));
            g.drawFittedText(primaryText, content.toNearestInt(), juce::Justification::centred, 1);
            break;
        }

        case Style::topology:
        {
            auto top = (active ? juce::Colour::fromRGB(46, 50, 58) : juce::Colour::fromRGB(30, 34, 41)).interpolatedWith(juce::Colours::white, hover);
            auto bot = (active ? juce::Colour::fromRGB(28, 31, 37) : juce::Colour::fromRGB(21, 24, 29));
            juce::ColourGradient grad(top, bounds.getX(), bounds.getY(), bot, bounds.getX(), bounds.getBottom(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(bounds, 4.0f);

            // Top illuminated LED strip when selected
            auto ledStrip = juce::Rectangle<float>(bounds.getX() + 6.0f, bounds.getY() + 3.0f, bounds.getWidth() - 12.0f, 2.5f);
            g.setColour(active ? accent : juce::Colour::fromRGB(56, 62, 72));
            g.fillRoundedRectangle(ledStrip, 1.2f);

            g.setColour(active ? accent.withAlpha(0.75f) : border);
            g.drawRoundedRectangle(bounds, 4.0f, active ? 1.2f : 1.0f);

            g.setColour(active ? juce::Colours::white : textOff.withAlpha(0.72f));
            g.setFont(makeFont(10.0f, juce::Font::bold));
            g.drawFittedText(primaryText, bounds.withTrimmedTop(5.0f).toNearestInt(), juce::Justification::centred, 1);
            break;
        }

        case Style::mode:
        {
            drawBody(bounds, 4.5f, false);
            auto segs = bounds.reduced(3.0f);
            auto left = segs.removeFromLeft(segs.getWidth() * 0.5f).reduced(1.0f);
            auto right = segs.reduced(1.0f);

            auto activeRect = active ? right : left;
            juce::ColourGradient grad(accent.brighter(0.10f), activeRect.getX(), activeRect.getY(),
                                      accent.darker(0.12f), activeRect.getX(), activeRect.getBottom(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(activeRect, 3.5f);

            g.setFont(makeFont(9.5f, juce::Font::bold));
            g.setColour(active ? textOff : textOn);
            g.drawFittedText(primaryText, left.toNearestInt(), juce::Justification::centred, 1);
            g.setColour(active ? textOn : textOff);
            g.drawFittedText(secondaryText, right.toNearestInt(), juce::Justification::centred, 1);
            break;
        }

        case Style::power:
        {
            drawBody(bounds, 4.0f, active);
            const float glyphSize = juce::jmin(bounds.getWidth(), bounds.getHeight()) - 10.0f;
            auto glyphArea = juce::Rectangle<float>(glyphSize, glyphSize).withCentre(bounds.getCentre());
            g.setColour(active ? textOn : textOff.withAlpha(0.85f));
            g.drawEllipse(glyphArea, 2.0f);
            g.drawLine(glyphArea.getCentreX(), glyphArea.getY() - 0.5f, glyphArea.getCentreX(), glyphArea.getCentreY(), 2.0f);
            break;
        }
    }
}

//==============================================================================
// NCompAudioProcessorEditor
//==============================================================================
NCompAudioProcessorEditor::NCompAudioProcessorEditor(NCompAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p), oledDisplay(p)
{
    addAndMakeVisible(meterLeft);
    addAndMakeVisible(meterRight);
    addAndMakeVisible(inputLedMeter);
    addAndMakeVisible(outputLedMeter);
    addAndMakeVisible(oledDisplay);
    addAndMakeVisible(tubePanel);
    tubePanel.bind(processor.getState(), NComp::params::kTube);

    // Channel knobs
    addSlider(in1Slider, "Input", NComp::params::input1, "dB");
    addSlider(in2Slider, "Input", NComp::params::input2, "dB");
    addSlider(attack1Slider, "Attack", NComp::params::attack1, "ms");
    addSlider(attack2Slider, "Attack", NComp::params::attack2, "ms");
    addSlider(release1Slider, "Release", NComp::params::release1, "ms");
    addSlider(release2Slider, "Release", NComp::params::release2, "ms");
    addSlider(thresh1Slider, "Threshold", NComp::params::threshold1, "dB");
    addSlider(thresh2Slider, "Threshold", NComp::params::threshold2, "dB");
    addSlider(ratio1Slider, "Ratio", NComp::params::ratio1, ":1");
    addSlider(ratio2Slider, "Ratio", NComp::params::ratio2, ":1");
    addSlider(out1Slider, "Output", NComp::params::output1, "dB");
    addSlider(out2Slider, "Output", NComp::params::output2, "dB");

    // Master & Tone knobs
    addSlider(kneeSlider, "Knee", NComp::params::knee, "dB");
    addSlider(rangeSlider, "Range", NComp::params::range, "dB");
    addSlider(driveSlider, "Drive", NComp::params::drive, "%");
    addSlider(mixSlider, "Mix", NComp::params::mix, "%");

    // 7 Precision horizontal sliders
    addCompactSlider(linkAmountSlider, linkAmountLabel, linkAmountVal, "LINK", NComp::params::linkAmount, "%");
    addCompactSlider(sidechainHpfSlider, sidechainHpfLabel, sidechainHpfVal, "SC HPF", NComp::params::sidechainHpf, "Hz");
    addCompactSlider(sidechainLpfSlider, sidechainLpfLabel, sidechainLpfVal, "SC LPF", NComp::params::sidechainLpf, "Hz");
    addCompactSlider(sidechainTiltSlider, sidechainTiltLabel, sidechainTiltVal, "SC TILT", NComp::params::sidechainTilt, "dB");
    addCompactSlider(sidechainFocusSlider, sidechainFocusLabel, sidechainFocusVal, "SC FOC", NComp::params::sidechainFocus, "dB");
    addCompactSlider(sidechainFocusFreqSlider, sidechainFocusFreqLabel, sidechainFocusFreqVal, "FOC FRQ", NComp::params::sidechainFocusFreq, "Hz");
    addCompactSlider(lookaheadSlider, lookaheadLabel, lookaheadVal, "LOOKAH", NComp::params::lookahead, "ms");

    // 7-Position Topology Strip (6 classic + flagship Transparent 20dB Dual-Stage)
    for (int i = 0; i < 7; ++i)
    {
        const juce::String btnLabel = (i == 6) ? "TRN  |  DUAL-STAGE"
                                               : juce::String(NComp::params::kCharacterLegendLabels[static_cast<size_t>(i)]);
        auto btn = std::make_unique<NCompButton>(NComp::params::kCharacterNames[static_cast<size_t>(i)],
                                                 NCompButton::Style::topology,
                                                 btnLabel);
        btn->setAccentColour(topologyAccentForIndex(i));
        btn->setTooltip(juce::String(NComp::params::kCharacterNames[static_cast<size_t>(i)]) + " - "
                      + NComp::params::kCharacterSubtitles[static_cast<size_t>(i)]);
        btn->onClick = [this, i]
        {
            setFloatParam(NComp::params::character, static_cast<float>(i));
            updateTopologyAccent(i);
            syncButtonsFromState();
            repaint();
        };
        addAndMakeVisible(*btn);
        topologyButtons[static_cast<size_t>(i)] = std::move(btn);
    }

    // Toolbar buttons
    configureToolbarButton(presetPrevButton);
    configureToolbarButton(presetNextButton);
    configureToolbarButton(presetSaveButton);
    configureToolbarButton(abCopyButton);
    configureToolbarButton(abAButton);
    configureToolbarButton(abBButton);
    configureToolbarButton(undoButton);
    configureToolbarButton(redoButton);
    configureToolbarButton(deltaButton, true);
    configureToolbarButton(softClipButton, true);
    configureToolbarButton(osButton);
    configureToolbarButton(scaleButton);
    configureToolbarButton(meterModeButton);

    addAndMakeVisible(presetDisplay);
    presetDisplay.onClick = [this]
    {
        if (!presetBrowser) return;
        if (presetBrowser->isOpen()) presetBrowser->close();
        else presetBrowser->open();
    };

    deltaButton.setTooltip("Audition Delta (Dry minus Wet) to hear exactly what is being compressed.");
    softClipButton.setTooltip("Enable transparent -0.3 dBFS mastering soft-clip ceiling on output.");
    osButton.setTooltip("Cycle oversampling factor (1x / 2x / 4x / 8x).");
    scaleButton.setTooltip("Change UI scale (75% / 100% / 125% / 150%).");
    meterModeButton.setTooltip("Cycle VU meter mode: Gain Reduction / Input / Output.");
    undoButton.setTooltip("Undo last parameter change.");
    redoButton.setTooltip("Redo parameter change.");
    powerButton.setTooltip("Toggle processing bypass (click-free crossfade).");
    autoGainButton.setTooltip("Perceptual K-weighted automatic loudness compensation.");
    autoRelButton.setTooltip("Program-dependent dual-stage release (ON) vs. exact manual single-stage release (OFF).");

    refreshPresetFileListAsync();

    presetPrevButton.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    presetNextButton.onClick = [this] { if (presetBrowser) presetBrowser->step(1); };
    presetSaveButton.onClick = [this] { savePreset(true); };

    abCopyButton.onClick = [this] { processor.copyActiveABSlotToInactive(); syncButtonsFromState(); };
    abAButton.onClick = [this] { processor.selectABSlot(0); setABButtonVisualState(true); };
    abBButton.onClick = [this] { processor.selectABSlot(1); setABButtonVisualState(false); };

    undoButton.onClick = [this] { processor.getUndoManager().undo(); syncButtonsFromState(); repaint(); };
    redoButton.onClick = [this] { processor.getUndoManager().redo(); syncButtonsFromState(); repaint(); };

    deltaButton.onClick = [this] { setChoiceParam(NComp::params::delta, deltaButton.getToggleState() ? 1 : 0); };
    softClipButton.onClick = [this] { setChoiceParam(NComp::params::softClip, softClipButton.getToggleState() ? 1 : 0); };

    osButton.onClick = [this]
    {
        int cur = 1;
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(processor.getState().getParameter(NComp::params::oversampling)))
            cur = c->getIndex();
        setChoiceParam(NComp::params::oversampling, (cur + 1) % 4);
        syncButtonsFromState();
    };

    scaleButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem(75,  "75%",  true, std::abs(currentUiScale - 0.75f) < 0.01f);
        menu.addItem(100, "100%", true, std::abs(currentUiScale - 1.00f) < 0.01f);
        menu.addItem(125, "125%", true, std::abs(currentUiScale - 1.25f) < 0.01f);
        menu.addItem(150, "150%", true, std::abs(currentUiScale - 1.50f) < 0.01f);
        menu.addItem(200, "200%", true, std::abs(currentUiScale - 2.00f) < 0.01f);
        juce::Component::SafePointer<NCompAudioProcessorEditor> safeThis(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&scaleButton),
                           [safeThis](int result)
                           {
                               if (safeThis != nullptr && result > 0)
                                   safeThis->applyUiScale(static_cast<float>(result) * 0.01f);
                           });
    };

    meterModeButton.onClick = [this]
    {
        int cur = 0;
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(processor.getState().getParameter(NComp::params::meterMode)))
            cur = c->getIndex();
        setChoiceParam(NComp::params::meterMode, (cur + 1) % 3);
        syncButtonsFromState();
    };

    // Control buttons
    addAndMakeVisible(linkButton);
    addAndMakeVisible(listenButton);
    addAndMakeVisible(scButton);
    addAndMakeVisible(autoGainButton);
    addAndMakeVisible(autoRelButton);
    addAndMakeVisible(mslrButton);
    addAndMakeVisible(powerButton);

    linkButton.onClick     = [this] { setChoiceParam(NComp::params::link, linkButton.getToggleState() ? 0 : 1); };
    scButton.onClick       = [this] { setChoiceParam(NComp::params::sidechain, scButton.getToggleState() ? 1 : 0); };
    listenButton.onClick   = [this] { setChoiceParam(NComp::params::sidechainListen, listenButton.getToggleState() ? 1 : 0); };
    mslrButton.onClick     = [this] { setChoiceParam(NComp::params::mslr, mslrButton.getToggleState() ? 1 : 0); };
    autoGainButton.onClick = [this] { setChoiceParam(NComp::params::autoGain, autoGainButton.getToggleState() ? 1 : 0); };
    autoRelButton.onClick  = [this] { setChoiceParam(NComp::params::autoRelease, autoRelButton.getToggleState() ? 1 : 0); };
    powerButton.onClick    = [this] { setChoiceParam(NComp::params::power, powerButton.getToggleState() ? 0 : 1); };

    // Inline numeric editor for double-clicking knob captions
    knobValueEditor.setMultiLine(false);
    knobValueEditor.setReturnKeyStartsNewLine(false);
    knobValueEditor.setScrollbarsShown(false);
    knobValueEditor.setJustification(juce::Justification::centred);
    knobValueEditor.setBorder({ 1, 2, 1, 2 });
    knobValueEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colour::fromRGB(20, 23, 28));
    knobValueEditor.setColour(juce::TextEditor::textColourId, juce::Colour::fromRGB(248, 244, 236));
    knobValueEditor.setColour(juce::TextEditor::outlineColourId, juce::Colour::fromRGB(234, 174, 78));
    knobValueEditor.setFont(makeFont(9.5f, juce::Font::bold));
    knobValueEditor.onReturnKey = [this] { endKnobCaptionEdit(true); };
    knobValueEditor.onEscapeKey = [this] { endKnobCaptionEdit(false); };
    knobValueEditor.onFocusLost = [this] { endKnobCaptionEdit(true); };
    addChildComponent(knobValueEditor);

    for (auto* s : getKnobSliders())
        s->addMouseListener(this, false);

    // Unified Overlay Preset Browser (added last so it renders on top)
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName = "nComp";
        adapter.filePatterns = "*.ncompreset;*.xml";
        adapter.getUserDirectory = [this] { return processor.getUserPresetDirectory(); };
        adapter.listPresets = [this]
        {
            std::vector<nbundle::PresetEntry> entries;
            for (int i = 1; i < processor.getNumPrograms(); ++i)
            {
                const auto meta = processor.getFactoryPresetMeta(i);
                nbundle::PresetEntry e;
                e.key = "factory:" + juce::String(i);
                e.name = meta.name;
                e.category = nbundle::cleanCategoryName(meta.category);
                e.isUser = false;
                e.factoryIndex = i;
                entries.push_back(std::move(e));
            }
            auto files = processor.getUserPresetFiles();
            const auto dir = processor.getUserPresetDirectory();
            for (const auto& f : files)
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                auto rel = f.getRelativePathFrom(dir).replaceCharacter('\\', '/');
                if (rel.endsWithIgnoreCase(".ncompreset"))
                    rel = rel.dropLastCharacters(11);
                e.name = rel;
                e.category = "User";
                e.isUser = true;
                e.file = f;
                entries.push_back(std::move(e));
            }
            return entries;
        };
        adapter.getCurrentKey = [this]() -> juce::String
        {
            if (processor.getCurrentPresetKind() == NCompAudioProcessor::PresetKind::factory)
                return "factory:" + juce::String(processor.getCurrentProgram());
            if (processor.getCurrentPresetKind() == NCompAudioProcessor::PresetKind::user)
                return "user:" + processor.getCurrentPresetFile().getFullPathName();
            return {};
        };
        adapter.loadPreset = [this](const nbundle::PresetEntry& entry, juce::String& statusOut) -> bool
        {
            if (entry.isUser)
            {
                juce::String err;
                if (processor.loadPresetFromFile(entry.file, &err))
                {
                    syncButtonsFromState();
                    syncPresetManager();
                    repaint();
                    statusOut = "Loaded user preset: " + entry.name;
                    return true;
                }
                statusOut = err.isNotEmpty() ? err : "Failed to load preset.";
                return false;
            }
            processor.setCurrentProgram(entry.factoryIndex);
            syncButtonsFromState();
            syncPresetManager();
            repaint();
            statusOut = "Loaded: " + entry.name + " (" + entry.category + ")";
            return true;
        };
        adapter.onSaveAs = [this] { savePreset(true); };
        adapter.onInit = [this]
        {
            processor.setCurrentProgram(1);
            syncButtonsFromState();
            syncPresetManager();
            repaint();
        };
        adapter.importPreset = [this](const juce::File& src, juce::String& statusOut) -> bool
        {
            auto dir = processor.getUserPresetDirectory();
            dir.createDirectory();
            auto dest = dir.getChildFile(src.getFileName());
            if (src != dest)
                src.copyFileTo(dest);
            juce::String err;
            if (processor.loadPresetFromFile(dest, &err))
            {
                syncButtonsFromState();
                syncPresetManager();
                repaint();
                statusOut = "Imported: " + dest.getFileNameWithoutExtension();
                return true;
            }
            statusOut = err.isNotEmpty() ? err : "Invalid nComp preset file.";
            return false;
        };
        adapter.onPresetChanged = [this] { syncPresetManager(); };

        presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
        addChildComponent(*presetBrowser);
    }

    syncButtonsFromState();
    syncPresetManager();

    startTimerHz(30);
    setSize(Layout::width, Layout::height);
    applyUiScale(nbundle::loadSavedUiScale("nComp", 1.0f, 0.75f, 2.0f), false);
}

NCompAudioProcessorEditor::~NCompAudioProcessorEditor()
{
    stopTimer();
    presetScanThread.stopThread(1000);
    setLookAndFeel(nullptr);

    for (auto* b : std::array<juce::TextButton*, 13>{ &presetPrevButton, &presetNextButton, &presetSaveButton,
                                                      &abCopyButton, &abAButton, &abBButton, &undoButton, &redoButton,
                                                      &deltaButton, &softClipButton, &osButton, &scaleButton, &meterModeButton })
        b->setLookAndFeel(nullptr);

    for (auto* s : getKnobSliders())
    {
        s->removeMouseListener(this);
        s->setLookAndFeel(nullptr);
    }

    for (auto* s : std::array<juce::Slider*, 7>{ &linkAmountSlider, &sidechainHpfSlider, &sidechainLpfSlider, &sidechainTiltSlider, &sidechainFocusSlider, &sidechainFocusFreqSlider, &lookaheadSlider })
        s->setLookAndFeel(nullptr);
}

void NCompAudioProcessorEditor::rebuildCachedBackground()
{
    cachedBackground = juce::Image(juce::Image::ARGB, Layout::width, Layout::height, true);
    juce::Graphics g(cachedBackground);

    // Obsidian anodized aluminum chassis gradient (unified nBundle Audio theme)
    juce::ColourGradient chassisGrad(nbundle::theme::kBgObsidian.brighter(0.04f), 0.0f, 0.0f,
                                     nbundle::theme::kSurfaceWell, 0.0f, static_cast<float>(Layout::height), false);
    g.setGradientFill(chassisGrad);
    g.fillAll();

    // Subtle horizontal brushed-metal micro-grain (cached once = 0% runtime CPU!)
    juce::Random rng(1337);
    for (int y = 0; y < Layout::height; y += 2)
    {
        const float alpha = 0.012f + rng.nextFloat() * 0.018f;
        g.setColour((rng.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha(alpha));
        g.drawHorizontalLine(y, 0.0f, static_cast<float>(Layout::width));
    }

    // Subtle top ambient highlight across chassis
    g.setColour(juce::Colours::white.withAlpha(0.05f));
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(Layout::width));
    g.drawHorizontalLine(Layout::bodyY - 4, 10.0f, static_cast<float>(Layout::width - 10));

    // Toolbar bay
    drawRecessedPanel(g, { static_cast<float>(Layout::toolbarX), static_cast<float>(Layout::toolbarY),
                           static_cast<float>(Layout::toolbarW), static_cast<float>(Layout::toolbarH) }, 5.0f);

    // Main bays
    drawRecessedPanel(g, { static_cast<float>(Layout::chPanelX), static_cast<float>(Layout::topChPanelY),
                           static_cast<float>(Layout::chPanelW), static_cast<float>(Layout::chPanelH) }, 6.0f);
    drawRecessedPanel(g, { static_cast<float>(Layout::chPanelX), static_cast<float>(Layout::botChPanelY),
                           static_cast<float>(Layout::chPanelW), static_cast<float>(Layout::chPanelH) }, 6.0f);
    drawRecessedPanel(g, { static_cast<float>(Layout::tonePanelX), static_cast<float>(Layout::tonePanelY),
                           static_cast<float>(Layout::tonePanelW), static_cast<float>(Layout::tonePanelH) }, 6.0f);
    drawRecessedPanel(g, { static_cast<float>(Layout::ctrlPanelX), static_cast<float>(Layout::ctrlPanelY),
                           static_cast<float>(Layout::ctrlPanelW), static_cast<float>(Layout::ctrlPanelH) }, 6.0f);
    drawRecessedPanel(g, { static_cast<float>(Layout::meterPanelX), static_cast<float>(Layout::meterPanelY),
                           static_cast<float>(Layout::meterPanelW), static_cast<float>(Layout::meterPanelH) }, 6.0f);

    // Precision hex corner screws on chassis
    drawScrew(g, 6.0f, 6.0f, 2.6f);
    drawScrew(g, static_cast<float>(Layout::width - 6), 6.0f, 2.6f);
    drawScrew(g, 6.0f, static_cast<float>(Layout::height - 6), 2.6f);
    drawScrew(g, static_cast<float>(Layout::width - 6), static_cast<float>(Layout::height - 6), 2.6f);

    // Knob scales (static ticks around all 16 knobs)
    const float r = static_cast<float>(Layout::knobSize) * 0.5f;
    auto centreOf = [&](const juce::Slider& s) -> juce::Point<float> { return s.getBounds().toFloat().getCentre(); };

    drawKnobTicks(g, centreOf(in1Slider), r, kBipolarScale, kBipolarProps);
    drawKnobTicks(g, centreOf(in2Slider), r, kBipolarScale, kBipolarProps);
    drawKnobTicks(g, centreOf(out1Slider), r, kBipolarScale, kBipolarProps);
    drawKnobTicks(g, centreOf(out2Slider), r, kBipolarScale, kBipolarProps);
    drawKnobTicks(g, centreOf(attack1Slider), r, kAttackScale, kAttackProps);
    drawKnobTicks(g, centreOf(attack2Slider), r, kAttackScale, kAttackProps);
    drawKnobTicks(g, centreOf(release1Slider), r, kReleaseScale, kReleaseProps);
    drawKnobTicks(g, centreOf(release2Slider), r, kReleaseScale, kReleaseProps);
    drawKnobTicks(g, centreOf(thresh1Slider), r, kThresholdScale, kThresholdProps);
    drawKnobTicks(g, centreOf(thresh2Slider), r, kThresholdScale, kThresholdProps);
    drawKnobTicks(g, centreOf(ratio1Slider), r, kRatioScale, kRatioProps);
    drawKnobTicks(g, centreOf(ratio2Slider), r, kRatioScale, kRatioProps);

    drawKnobTicks(g, centreOf(kneeSlider), r, kKneeScale, kBipolarProps);
    drawKnobTicks(g, centreOf(rangeSlider), r, kRangeScale, kBipolarProps);
    drawKnobTicks(g, centreOf(driveSlider), r, kDriveScale, kBipolarProps);
    drawKnobTicks(g, centreOf(mixSlider), r, kMixScale, kBipolarProps);
}

void NCompAudioProcessorEditor::paint(juce::Graphics& g)
{
    if (cachedBackground.isNull())
        rebuildCachedBackground();

    g.drawImageAt(cachedBackground, 0, 0);

    const auto accent = lnf.getAccentColour();
    const auto headerCol = juce::Colour::fromRGB(224, 218, 206).withAlpha(0.76f);

    // Brand logo in top-left of toolbar
    drawShadowedText(g, "nComp", { 20.0f, 12.0f, 74.0f, 18.0f }, juce::Justification::centredLeft,
                     makeFont(16.0f, juce::Font::bold), juce::Colour::fromRGB(248, 244, 236));
    drawShadowedText(g, "MASTERING", { 21.0f, 30.0f, 74.0f, 10.0f }, juce::Justification::centredLeft,
                     makeFont(7.0f, juce::Font::bold), accent.withAlpha(0.88f));

    // Section headers
    const bool msMode = (lastMslrModeIndex == 1);
    drawShadowedText(g, msMode ? "MID CHANNEL" : "LEFT CHANNEL",
                     { static_cast<float>(Layout::chPanelX + 14), static_cast<float>(Layout::topChPanelY + 8), 140.0f, 12.0f },
                     juce::Justification::centredLeft, makeFont(8.4f, juce::Font::bold), headerCol);
    drawShadowedText(g, msMode ? "SIDE CHANNEL" : "RIGHT CHANNEL",
                     { static_cast<float>(Layout::chPanelX + 14), static_cast<float>(Layout::botChPanelY + 8), 140.0f, 12.0f },
                     juce::Justification::centredLeft, makeFont(8.4f, juce::Font::bold), headerCol);

    // Topology section header & active circuit subtitle
    drawShadowedText(g, "CIRCUIT TOPOLOGY",
                     { static_cast<float>(Layout::tonePanelX + 12), static_cast<float>(Layout::tonePanelY + 8), 162.0f, 12.0f },
                     juce::Justification::centredLeft, makeFont(8.4f, juce::Font::bold), headerCol);
    const int charIdx = juce::jlimit(0, 6, lastCharacterIndex);
    drawShadowedText(g, NComp::params::characterSubtitleFromValue(static_cast<float>(charIdx)).toUpperCase(),
                     { static_cast<float>(Layout::tonePanelX + 12), static_cast<float>(Layout::tonePanelY + 21), 162.0f, 11.0f },
                     juce::Justification::centredLeft, makeFont(7.4f, juce::Font::bold), accent);

    // Control & OLED header
    drawShadowedText(g, "ANALYZER & SIDECHAIN",
                     { static_cast<float>(Layout::ctrlPanelX + 12), static_cast<float>(Layout::ctrlPanelY + 8), 188.0f, 12.0f },
                     juce::Justification::centredLeft, makeFont(8.4f, juce::Font::bold), headerCol);

    // Metering nameplate ("nComp" — unified branding!)
    drawShadowedText(g, "nComp",
                     { static_cast<float>(Layout::meterPanelX + 26), static_cast<float>(Layout::meterPanelY + 148), 130.0f, 16.0f },
                     juce::Justification::centred, makeFont(12.5f, juce::Font::bold), juce::Colour::fromRGB(240, 236, 228));
    drawShadowedText(g, "IN",
                     { static_cast<float>(Layout::meterPanelX + 3), static_cast<float>(Layout::meterPanelY + 338), 18.0f, 11.0f },
                     juce::Justification::centred, makeFont(7.2f, juce::Font::bold), headerCol);
    drawShadowedText(g, "OUT",
                     { static_cast<float>(Layout::meterPanelX + Layout::meterPanelW - 22), static_cast<float>(Layout::meterPanelY + 338), 20.0f, 11.0f },
                     juce::Justification::centred, makeFont(7.2f, juce::Font::bold), headerCol);

    // Always-visible knob titles + crisp live values
    for (auto* slider : getKnobSliders())
    {
        if (slider == editingSlider && knobValueEditor.isVisible())
            continue;

        const auto area = knobCaptionRect(*slider);
        auto titleRect = area.withHeight(11.0f);
        auto valueRect = area.withTrimmedTop(12.0f);

        drawShadowedText(g, slider->getName().toUpperCase(), titleRect, juce::Justification::centred,
                         makeFont(8.0f, juce::Font::bold), juce::Colour::fromRGB(216, 214, 208).withAlpha(0.86f));

        const bool activeDrag = slider->isMouseOverOrDragging();
        drawShadowedText(g, formatKnobReadout(*slider), valueRect, juce::Justification::centred,
                         makeFont(8.2f, juce::Font::bold),
                         activeDrag ? accent.brighter(0.2f) : juce::Colour::fromRGB(168, 174, 184));
    }
}

void NCompAudioProcessorEditor::resized()
{
    tubePanel.setBounds(10, 424, Layout::width - 20, 96);
    // 1. Top Toolbar Layout
    const int ty = Layout::toolbarY + (Layout::toolbarH - Layout::toolbarBtnH) / 2;
    const int bh = Layout::toolbarBtnH;

    powerButton.setBounds(100, ty, 30, bh);
    presetPrevButton.setBounds(142, ty, 26, bh);
    presetDisplay.setBounds(172, ty, 368, bh);
    presetNextButton.setBounds(544, ty, 26, bh);
    presetSaveButton.setBounds(576, ty, 48, bh);
    if (presetBrowser)
        presetBrowser->setBounds(0, 0, Layout::width, Layout::height);

    abAButton.setBounds(638, ty, 26, bh);
    abCopyButton.setBounds(668, ty, 22, bh);
    abBButton.setBounds(694, ty, 26, bh);

    undoButton.setBounds(734, ty, 46, bh);
    redoButton.setBounds(784, ty, 46, bh);

    deltaButton.setBounds(846, ty, 56, bh);
    softClipButton.setBounds(908, ty, 48, bh);
    osButton.setBounds(962, ty, 48, bh);
    scaleButton.setBounds(1016, ty, 52, bh);
    // Align right edge cleanly
    const int rightShift = (Layout::toolbarX + Layout::toolbarW - 10) - scaleButton.getRight();
    if (rightShift > 0)
    {
        deltaButton.setBounds(deltaButton.getBounds().translated(rightShift, 0));
        softClipButton.setBounds(softClipButton.getBounds().translated(rightShift, 0));
        osButton.setBounds(osButton.getBounds().translated(rightShift, 0));
        scaleButton.setBounds(scaleButton.getBounds().translated(rightShift, 0));
    }

    // 2. Dual Channel Strip Knobs
    auto placeKnob = [](juce::Slider& s, int cx, int cy)
    {
        s.setBounds(cx - Layout::knobSize / 2, cy - Layout::knobSize / 2, Layout::knobSize, Layout::knobSize);
    };

    const std::array<juce::Slider*, 6> topRow { &in1Slider, &attack1Slider, &release1Slider, &thresh1Slider, &ratio1Slider, &out1Slider };
    const std::array<juce::Slider*, 6> botRow { &in2Slider, &attack2Slider, &release2Slider, &thresh2Slider, &ratio2Slider, &out2Slider };
    for (int i = 0; i < 6; ++i)
    {
        const int cx = Layout::chKnobStartX + 36 + i * Layout::chKnobSpacing;
        placeKnob(*topRow[static_cast<size_t>(i)], cx, Layout::topKnobY + 34);
        placeKnob(*botRow[static_cast<size_t>(i)], cx, Layout::botKnobY + 34);
    }

    // 3. Topology & Tone Module
    const int topoX = Layout::tonePanelX + 10;
    const int topoY = Layout::tonePanelY + 36;
    const int topoW = 52;
    const int topoH = 24;
    const int topoGap = 5;
    for (int i = 0; i < 6; ++i)
    {
        const int col = i % 3;
        const int row = i / 3;
        topologyButtons[static_cast<size_t>(i)]->setBounds(topoX + col * (topoW + topoGap),
                                                           topoY + row * (topoH + topoGap),
                                                           topoW, topoH);
    }
    // Full-width flagship 7th button: Transparent Dual-Stage 20dB Leveler
    topologyButtons[6]->setBounds(topoX, topoY + 2 * (topoH + topoGap), topoW * 3 + topoGap * 2, 24);

    const int toneCol1X = Layout::tonePanelX + 48;
    const int toneCol2X = Layout::tonePanelX + 138;
    placeKnob(kneeSlider,  toneCol1X, Layout::tonePanelY + 172);
    placeKnob(rangeSlider, toneCol2X, Layout::tonePanelY + 172);
    placeKnob(driveSlider, toneCol1X, Layout::tonePanelY + 284);
    placeKnob(mixSlider,   toneCol2X, Layout::tonePanelY + 284);

    // 4. OLED Display & Control Module
    oledDisplay.setBounds(Layout::ctrlPanelX + 8, Layout::ctrlPanelY + 24, Layout::ctrlPanelW - 16, 94);

    auto placeSliderRow = [&](juce::Label& lbl, juce::Slider& s, juce::Label& valLbl, int rowIdx)
    {
        const int y = Layout::ctrlPanelY + 123 + rowIdx * 17;
        lbl.setBounds(Layout::ctrlPanelX + 8, y, 48, 15);
        s.setBounds(Layout::ctrlPanelX + 58, y, 96, 15);
        valLbl.setBounds(Layout::ctrlPanelX + 156, y, 48, 15);
    };

    placeSliderRow(linkAmountLabel, linkAmountSlider, linkAmountVal, 0);
    placeSliderRow(sidechainHpfLabel, sidechainHpfSlider, sidechainHpfVal, 1);
    placeSliderRow(sidechainLpfLabel, sidechainLpfSlider, sidechainLpfVal, 2);
    placeSliderRow(sidechainTiltLabel, sidechainTiltSlider, sidechainTiltVal, 3);
    placeSliderRow(sidechainFocusLabel, sidechainFocusSlider, sidechainFocusVal, 4);
    placeSliderRow(sidechainFocusFreqLabel, sidechainFocusFreqSlider, sidechainFocusFreqVal, 5);
    placeSliderRow(lookaheadLabel, lookaheadSlider, lookaheadVal, 6);

    const int btnX = Layout::ctrlPanelX + 10;
    const int btnGap = 6;
    const int btnW = (Layout::ctrlPanelW - 20 - btnGap) / 2;
    const int btnH = 26;
    const int row1Y = Layout::ctrlPanelY + 248;
    const int row2Y = row1Y + btnH + btnGap;
    const int row3Y = row2Y + btnH + btnGap;

    linkButton.setBounds(btnX, row1Y, btnW, btnH);
    listenButton.setBounds(btnX + btnW + btnGap, row1Y, btnW, btnH);
    scButton.setBounds(btnX, row2Y, btnW, btnH);
    autoGainButton.setBounds(btnX + btnW + btnGap, row2Y, btnW, btnH);
    autoRelButton.setBounds(btnX, row3Y, btnW, 28);
    mslrButton.setBounds(btnX + btnW + btnGap, row3Y, btnW, 28);

    // 5. Metering Bay
    inputLedMeter.setBounds(Layout::meterPanelX + 6, Layout::meterPanelY + 14, 12, 320);
    outputLedMeter.setBounds(Layout::meterPanelX + Layout::meterPanelW - 18, Layout::meterPanelY + 14, 12, 320);

    const int vuX = Layout::meterPanelX + 24;
    const int vuW = Layout::meterPanelW - 48;
    const int vuH = 122;
    meterLeft.setBounds(vuX, Layout::meterPanelY + 16, vuW, vuH);
    meterModeButton.setBounds(vuX + (vuW - 64) / 2, Layout::meterPanelY + 168, 64, 20);
    meterRight.setBounds(vuX, Layout::meterPanelY + 202, vuW, vuH);

    rebuildCachedBackground();
}

void NCompAudioProcessorEditor::mouseDown(const juce::MouseEvent& event)
{
    if (editingSlider == nullptr || !event.mods.isLeftButtonDown())
        return;

    if (event.originalComponent == &knobValueEditor || knobValueEditor.isParentOf(event.originalComponent))
        return;

    endKnobCaptionEdit(true);
}

void NCompAudioProcessorEditor::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (event.eventComponent == this && event.mods.isLeftButtonDown())
    {
        if (auto* slider = findSliderForCaptionPoint(event.position))
        {
            beginKnobCaptionEdit(*slider);
            return;
        }
    }
    juce::AudioProcessorEditor::mouseDoubleClick(event);
}

void NCompAudioProcessorEditor::timerCallback()
{
    const bool powerOn = syncButtonsFromState();
    const float fall = powerOn ? 0.18f : 0.09f;

    meterLeft.setPowerState(powerOn);
    meterRight.setPowerState(powerOn);
    meterLeft.setValue(powerOn ? processor.getMeterL().load() : 0.0f, fall);
    meterRight.setValue(powerOn ? processor.getMeterR().load() : 0.0f, fall);

    inputLedMeter.setLevel(processor.getDsp().getInputLevelL(), processor.getDsp().getInputLevelR());
    outputLedMeter.setLevel(processor.getDsp().getOutputLevelL(), processor.getDsp().getOutputLevelR());

    oledDisplay.repaint();
    syncPresetManager();
}

void NCompAudioProcessorEditor::addSlider(juce::Slider& slider, const juce::String& name, const juce::String& paramId, const juce::String& suffix)
{
    slider.setName(name);
    slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    slider.setRotaryParameters(kLegendStartAngle, kLegendEndAngle, true);
    slider.setLookAndFeel(&lnf);
    addAndMakeVisible(slider);
    sliderAttachments.emplace_back(std::make_unique<SliderAttachment>(processor.getState(), paramId, slider));
    slider.setPopupDisplayEnabled(false, false, nullptr);

    if (auto* parameter = processor.getState().getParameter(paramId))
    {
        const double minVal = static_cast<double>(parameter->convertFrom0to1(0.0f));
        const double maxVal = static_cast<double>(parameter->convertFrom0to1(1.0f));
        const double defVal = static_cast<double>(parameter->convertFrom0to1(parameter->getDefaultValue()));
        slider.setDoubleClickReturnValue(true, defVal); // Fixed: resets to true default value!

        slider.valueFromTextFunction = [parameter, suffix, minVal, maxVal](const juce::String& text)
        {
            const double fb = static_cast<double>(parameter->convertFrom0to1(parameter->getValue()));
            return parseSliderEntry(text, suffix, fb, minVal, maxVal);
        };
    }

    slider.onValueChange = [this] { repaint(); };
    slider.onDragStart   = [this] { repaint(); };
    slider.onDragEnd     = [this] { repaint(); };

    slider.getProperties().set("paramId", paramId);
    slider.getProperties().set("suffix", suffix);
    if (!static_cast<bool>(slider.getProperties().getWithDefault("nbTyped", false)))
    {
        slider.getProperties().set("nbTyped", true);
        nbundle::detail::RightClickNumericListener::instance().attachTo(slider);
    }
}

void NCompAudioProcessorEditor::addCompactSlider(juce::Slider& slider,
                                                 juce::Label& label,
                                                 juce::Label& valueLabel,
                                                 const juce::String& name,
                                                 const juce::String& paramId,
                                                 const juce::String& suffix)
{
    label.setText(name, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centredLeft);
    label.setFont(makeFont(8.2f, juce::Font::bold));
    label.setColour(juce::Label::textColourId, juce::Colour::fromRGB(196, 200, 208));
    label.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(label);

    valueLabel.setJustificationType(juce::Justification::centredRight);
    valueLabel.setFont(makeFont(8.2f, juce::Font::bold));
    valueLabel.setColour(juce::Label::textColourId, juce::Colour::fromRGB(234, 174, 78));
    valueLabel.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(valueLabel);

    slider.setName(name);
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    slider.setLookAndFeel(&lnf);
    addAndMakeVisible(slider);
    sliderAttachments.emplace_back(std::make_unique<SliderAttachment>(processor.getState(), paramId, slider));

    if (auto* parameter = processor.getState().getParameter(paramId))
    {
        const double defVal = static_cast<double>(parameter->convertFrom0to1(parameter->getDefaultValue()));
        slider.setDoubleClickReturnValue(true, defVal);
    }

    slider.onValueChange = [&slider, &valueLabel, paramId]
    {
        valueLabel.setText(formatCompactValue(paramId, slider.getValue()), juce::dontSendNotification);
    };
    valueLabel.setText(formatCompactValue(paramId, slider.getValue()), juce::dontSendNotification);
    juce::ignoreUnused(suffix);
}

void NCompAudioProcessorEditor::setChoiceParam(const juce::String& paramId, int index)
{
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(processor.getState().getParameter(paramId)))
    {
        const float norm = choice->convertTo0to1(static_cast<float>(index));
        choice->beginChangeGesture();
        choice->setValueNotifyingHost(norm);
        choice->endChangeGesture();
    }
}

void NCompAudioProcessorEditor::setFloatParam(const juce::String& paramId, float value)
{
    if (auto* param = dynamic_cast<juce::RangedAudioParameter*>(processor.getState().getParameter(paramId)))
    {
        const float norm = param->convertTo0to1(value);
        param->beginChangeGesture();
        param->setValueNotifyingHost(norm);
        param->endChangeGesture();
    }
}

void NCompAudioProcessorEditor::configureToolbarButton(juce::TextButton& button, bool toggledButton)
{
    button.setClickingTogglesState(toggledButton);
    button.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    button.setLookAndFeel(&lnf);
    addAndMakeVisible(button);
}

void NCompAudioProcessorEditor::updateTopologyAccent(int characterIdx)
{
    const auto accent = topologyAccentForIndex(characterIdx);
    lnf.setAccentColour(accent);
    oledDisplay.setAccentColour(accent);
    linkButton.setAccentColour(accent);
    listenButton.setAccentColour(accent);
    scButton.setAccentColour(accent);
    autoGainButton.setAccentColour(accent);
    autoRelButton.setAccentColour(accent);
    mslrButton.setAccentColour(accent);
    powerButton.setAccentColour(accent);

    for (auto* lbl : std::array<juce::Label*, 7>{ &linkAmountVal, &sidechainHpfVal, &sidechainLpfVal, &sidechainTiltVal, &sidechainFocusVal, &sidechainFocusFreqVal, &lookaheadVal })
        lbl->setColour(juce::Label::textColourId, accent);
}

void NCompAudioProcessorEditor::applyUiScale(float scale, bool persist)
{
    currentUiScale = juce::jlimit(0.75f, 2.00f, scale);
    scaleButton.setButtonText(juce::String(juce::roundToInt(currentUiScale * 100.0f)) + "%");
    setScaleFactor(currentUiScale);
    setSize(Layout::width, Layout::height);
    if (persist)
        nbundle::saveUiScale("nComp", currentUiScale);
}

void NCompAudioProcessorEditor::PresetScanThread::requestScan(juce::File dir, uint64_t gen)
{
    stopThread(500);
    {
        const juce::ScopedLock sl(lock);
        targetDir = std::move(dir);
        targetGen = gen;
    }
    startThread();
}

void NCompAudioProcessorEditor::PresetScanThread::run()
{
    juce::File presetDirectory;
    uint64_t scanGeneration = 0;
    {
        const juce::ScopedLock sl(lock);
        presetDirectory = targetDir;
        scanGeneration = targetGen;
    }

    if (threadShouldExit())
        return;

    std::vector<juce::File> presetFiles;
    if (presetDirectory.exists())
    {
        auto files = presetDirectory.findChildFiles(juce::File::findFiles, true, "*.ncompreset");
        if (threadShouldExit())
            return;
        presetFiles.assign(files.begin(), files.end());
        std::sort(presetFiles.begin(), presetFiles.end(), [&presetDirectory](const juce::File& a, const juce::File& b)
        {
            return a.getRelativePathFrom(presetDirectory).compareIgnoreCase(b.getRelativePathFrom(presetDirectory)) < 0;
        });
    }

    if (threadShouldExit())
        return;

    juce::Component::SafePointer<NCompAudioProcessorEditor> safeThis(&owner);
    juce::MessageManager::callAsync([safeThis, presetFiles = std::move(presetFiles), scanGeneration]() mutable
    {
        if (safeThis == nullptr)
            return;
        if (safeThis->presetScanGeneration.load(std::memory_order_relaxed) != scanGeneration)
            return;
        safeThis->applyUserPresetFiles(std::move(presetFiles));
    });
}

void NCompAudioProcessorEditor::refreshPresetFileListAsync()
{
    const auto scanGeneration = presetScanGeneration.fetch_add(1, std::memory_order_relaxed) + 1;
    presetScanThread.requestScan(processor.getUserPresetDirectory(), scanGeneration);
}

void NCompAudioProcessorEditor::applyUserPresetFiles(std::vector<juce::File> files)
{
    userPresetFiles = std::move(files);
    if (presetBrowser)
        presetBrowser->refresh();
    syncPresetManager();
}

void NCompAudioProcessorEditor::rebuildPresetMenu()
{
    syncingPresetBox = true;
    presetBox.clear(juce::dontSendNotification);

    auto* rootMenu = presetBox.getRootMenu();
    rootMenu->addItem(kManualPresetItemId, "Manual");
    rootMenu->addSeparator();
    rootMenu->addSectionHeader("Factory Presets");

    // Group factory presets into clean category submenus
    std::map<juce::String, juce::PopupMenu> categoryMenus;
    std::vector<juce::String> categoryOrder;

    for (int i = 1; i < processor.getNumPrograms(); ++i)
    {
        const auto meta = processor.getFactoryPresetMeta(i);
        const juce::String cat(meta.category);
        if (categoryMenus.find(cat) == categoryMenus.end())
            categoryOrder.push_back(cat);
        categoryMenus[cat].addItem(kFactoryPresetItemBase + i, meta.name);
    }

    for (const auto& cat : categoryOrder)
    {
        const auto label = cat.contains(" ") ? cat.fromFirstOccurrenceOf(" ", false, false) : cat;
        rootMenu->addSubMenu(label, categoryMenus[cat]);
    }

    if (!userPresetFiles.empty())
    {
        rootMenu->addSeparator();
        rootMenu->addSectionHeader("User Presets");
        const auto presetDir = processor.getUserPresetDirectory();
        for (size_t i = 0; i < userPresetFiles.size(); ++i)
        {
            auto rel = userPresetFiles[i].getRelativePathFrom(presetDir).replaceCharacter('\\', '/');
            if (rel.endsWithIgnoreCase(".ncompreset"))
                rel = rel.dropLastCharacters(11);
            rootMenu->addItem(kUserPresetItemBase + static_cast<int>(i), rel);
        }
    }

    syncingPresetBox = false;
    syncPresetManager();
}

void NCompAudioProcessorEditor::syncPresetManager()
{
    const bool dirty = processor.isCurrentPresetDirty();
    const auto presetName = processor.getCurrentPresetName();
    const auto kind = processor.getCurrentPresetKind();

    juce::String tag = "MANUAL";
    juce::String cat;
    if (kind == NCompAudioProcessor::PresetKind::factory)
    {
        tag = "FACTORY";
        const auto meta = processor.getFactoryPresetMeta(processor.getCurrentProgram());
        cat = nbundle::cleanCategoryName(meta.category);
    }
    else if (kind == NCompAudioProcessor::PresetKind::user)
    {
        tag = "USER";
        cat = "User";
    }

    presetDisplay.setContent(tag, dirty ? (presetName + " *") : presetName, cat, lnf.getAccentColour());
    const auto dash = juce::String::fromUTF8(" \xe2\x80\x94 ");
    presetDisplay.setTooltip(dirty ? presetName + " (Modified)" + dash + "Click to browse presets"
                                   : presetName + dash + "Click to browse presets");
}

void NCompAudioProcessorEditor::handlePresetSelectionChange()
{
    if (syncingPresetBox)
        return;

    const int selectedId = presetBox.getSelectedId();
    if (selectedId == kManualPresetItemId)
    {
        processor.markCurrentStateAsManual();
        syncPresetManager();
        return;
    }

    if (selectedId >= kFactoryPresetItemBase && selectedId < kUserPresetItemBase)
    {
        processor.setCurrentProgram(selectedId - kFactoryPresetItemBase);
        syncButtonsFromState();
        syncPresetManager();
        repaint();
        return;
    }

    if (selectedId >= kUserPresetItemBase)
    {
        const int idx = selectedId - kUserPresetItemBase;
        if (juce::isPositiveAndBelow(idx, static_cast<int>(userPresetFiles.size())))
        {
            juce::String err;
            if (!processor.loadPresetFromFile(userPresetFiles[static_cast<size_t>(idx)], &err))
                showPresetMessage("Preset Load Failed", err);
            syncButtonsFromState();
            refreshPresetFileListAsync();
            repaint();
        }
    }
}

void NCompAudioProcessorEditor::stepPreset(int direction)
{
    std::vector<int> ids;
    for (int i = 1; i < processor.getNumPrograms(); ++i)
        ids.push_back(kFactoryPresetItemBase + i);
    for (size_t i = 0; i < userPresetFiles.size(); ++i)
        ids.push_back(kUserPresetItemBase + static_cast<int>(i));

    if (ids.empty())
        return;

    const int cur = getCurrentPresetItemId();
    auto it = std::find(ids.begin(), ids.end(), cur);
    int nextId = ids.front();

    if (direction > 0)
        nextId = (it == ids.end() || (it + 1) == ids.end()) ? ids.front() : *(it + 1);
    else
        nextId = (it == ids.end() || it == ids.begin()) ? ids.back() : *(it - 1);

    presetBox.setSelectedId(nextId, juce::sendNotification);
}

void NCompAudioProcessorEditor::openPresetFile()
{
    auto startDir = processor.getUserPresetDirectory();
    activeFileChooser = std::make_unique<juce::FileChooser>("Open nComp preset", startDir, "*.ncompreset", true, false, this);
    juce::Component::SafePointer<NCompAudioProcessorEditor> safeThis(this);
    activeFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                   [safeThis](const juce::FileChooser& chooser)
                                   {
                                       if (safeThis == nullptr)
                                           return;
                                       auto chosen = chooser.getResult();
                                       safeThis->activeFileChooser.reset();
                                       if (chosen == juce::File())
                                           return;
                                       juce::String err;
                                       if (!safeThis->processor.loadPresetFromFile(chosen, &err))
                                       {
                                           safeThis->showPresetMessage("Preset Load Failed", err);
                                           return;
                                       }
                                       safeThis->syncButtonsFromState();
                                       safeThis->refreshPresetFileListAsync();
                                       safeThis->repaint();
                                   });
}

void NCompAudioProcessorEditor::savePreset(bool forceSaveAs)
{
    juce::File target = processor.getCurrentPresetFile();
    if (forceSaveAs || processor.getCurrentPresetKind() != NCompAudioProcessor::PresetKind::user || target == juce::File())
    {
        auto name = processor.getCurrentPresetName().fromLastOccurrenceOf("/", false, false).trim();
        name = name.retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_()");
        if (name.isEmpty())
            name = "nComp Preset";

        auto initFile = processor.getUserPresetDirectory().getChildFile(name).withFileExtension(".ncompreset");
        activeFileChooser = std::make_unique<juce::FileChooser>("Save nComp preset", initFile, "*.ncompreset", true, false, this);
        juce::Component::SafePointer<NCompAudioProcessorEditor> safeThis(this);
        activeFileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                       [safeThis](const juce::FileChooser& chooser)
                                       {
                                           if (safeThis == nullptr)
                                               return;
                                           auto chosen = chooser.getResult();
                                           safeThis->activeFileChooser.reset();
                                           if (chosen == juce::File())
                                               return;
                                           juce::String err;
                                           if (!safeThis->processor.savePresetToFile(chosen, &err))
                                               safeThis->showPresetMessage("Preset Save Failed", err);
                                           safeThis->refreshPresetFileListAsync();
                                       });
        return;
    }

    juce::String err;
    if (!processor.savePresetToFile(target, &err))
        showPresetMessage("Preset Save Failed", err);
    refreshPresetFileListAsync();
}

void NCompAudioProcessorEditor::showPresetMessage(const juce::String& title, const juce::String& message) const
{
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, title, message);
}

int NCompAudioProcessorEditor::getCurrentPresetItemId() const
{
    switch (processor.getCurrentPresetKind())
    {
        case NCompAudioProcessor::PresetKind::factory:
            return kFactoryPresetItemBase + processor.getCurrentProgram();
        case NCompAudioProcessor::PresetKind::user:
        {
            const auto currentFile = processor.getCurrentPresetFile();
            for (size_t i = 0; i < userPresetFiles.size(); ++i)
                if (userPresetFiles[i] == currentFile)
                    return kUserPresetItemBase + static_cast<int>(i);
            return 0;
        }
        case NCompAudioProcessor::PresetKind::manual:
        default:
            return kManualPresetItemId;
    }
}

bool NCompAudioProcessorEditor::syncButtonsFromState()
{
    const auto getIdx = [&](const char* id) -> int
    {
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(processor.getState().getParameter(id)))
            return c->getIndex();
        return 0;
    };

    const int mslrIdx = getIdx(NComp::params::mslr);
    const int osIdx = getIdx(NComp::params::oversampling);
    const int meterIdx = getIdx(NComp::params::meterMode);
    const bool powerOn = getIdx(NComp::params::power) == 0;

    int charIdx = 0;
    if (auto* p = processor.getState().getRawParameterValue(NComp::params::character))
        charIdx = NComp::params::characterIndexFromValue(p->load());

    linkButton.setToggleState(getIdx(NComp::params::link) == 0, juce::dontSendNotification);
    listenButton.setToggleState(getIdx(NComp::params::sidechainListen) == 1, juce::dontSendNotification);
    scButton.setToggleState(getIdx(NComp::params::sidechain) == 1, juce::dontSendNotification);
    autoGainButton.setToggleState(getIdx(NComp::params::autoGain) == 1, juce::dontSendNotification);
    autoRelButton.setToggleState(getIdx(NComp::params::autoRelease) == 1, juce::dontSendNotification);
    mslrButton.setToggleState(mslrIdx == 1, juce::dontSendNotification);
    powerButton.setToggleState(powerOn, juce::dontSendNotification);
    deltaButton.setToggleState(getIdx(NComp::params::delta) == 1, juce::dontSendNotification);
    softClipButton.setToggleState(getIdx(NComp::params::softClip) == 1, juce::dontSendNotification);

    static constexpr std::array<const char*, 4> osLabels { "1x", "2x", "4x", "8x" };
    osButton.setButtonText(osLabels[static_cast<size_t>(juce::jlimit(0, 3, osIdx))]);

    static constexpr std::array<const char*, 3> meterLabels { "VU: GR", "VU: IN", "VU: OUT" };
    meterModeButton.setButtonText(meterLabels[static_cast<size_t>(juce::jlimit(0, 2, meterIdx))]);
    if (lastMeterModeIndex != meterIdx)
    {
        lastMeterModeIndex = meterIdx;
        meterLeft.setMeterMode(meterIdx);
        meterRight.setMeterMode(meterIdx);
    }

    for (int i = 0; i < 7; ++i)
        topologyButtons[static_cast<size_t>(i)]->setToggleState(i == charIdx, juce::dontSendNotification);

    if (lastCharacterIndex != charIdx)
    {
        lastCharacterIndex = charIdx;
        updateTopologyAccent(charIdx);
        repaint();
    }

    if (lastMslrModeIndex != mslrIdx)
    {
        lastMslrModeIndex = mslrIdx;
        repaint();
    }

    undoButton.setEnabled(processor.getUndoManager().canUndo());
    redoButton.setEnabled(processor.getUndoManager().canRedo());
    setABButtonVisualState(processor.getCurrentABSlot() == 0);

    return powerOn;
}

void NCompAudioProcessorEditor::setABButtonVisualState(bool slotAActive)
{
    abCopyButton.setButtonText(slotAActive ? ">" : "<");
    abAButton.setToggleState(slotAActive, juce::dontSendNotification);
    abBButton.setToggleState(!slotAActive, juce::dontSendNotification);
}

std::array<juce::Slider*, 16> NCompAudioProcessorEditor::getKnobSliders()
{
    return { &in1Slider, &attack1Slider, &release1Slider, &thresh1Slider, &ratio1Slider, &out1Slider,
             &in2Slider, &attack2Slider, &release2Slider, &thresh2Slider, &ratio2Slider, &out2Slider,
             &kneeSlider, &rangeSlider, &driveSlider, &mixSlider };
}

std::array<const juce::Slider*, 16> NCompAudioProcessorEditor::getKnobSliders() const
{
    return { &in1Slider, &attack1Slider, &release1Slider, &thresh1Slider, &ratio1Slider, &out1Slider,
             &in2Slider, &attack2Slider, &release2Slider, &thresh2Slider, &ratio2Slider, &out2Slider,
             &kneeSlider, &rangeSlider, &driveSlider, &mixSlider };
}

juce::Slider* NCompAudioProcessorEditor::findSliderForCaptionPoint(juce::Point<float> point)
{
    for (auto* s : getKnobSliders())
        if (knobCaptionRect(*s).expanded(4.0f, 3.0f).contains(point))
            return s;
    return nullptr;
}

void NCompAudioProcessorEditor::beginKnobCaptionEdit(juce::Slider& slider)
{
    if (editingSlider != nullptr && editingSlider != &slider)
        endKnobCaptionEdit(false);

    editingSlider = &slider;
    knobValueEditor.setText(juce::String(slider.getValue(), 2), juce::dontSendNotification);
    knobValueEditor.setBounds(knobCaptionRect(slider).withTrimmedTop(8.0f).expanded(2.0f, 2.0f).toNearestInt());
    knobValueEditor.setVisible(true);
    knobValueEditor.toFront(false);
    knobValueEditor.grabKeyboardFocus();
    knobValueEditor.selectAll();
    repaint();
}

void NCompAudioProcessorEditor::endKnobCaptionEdit(bool applyValue)
{
    auto* slider = editingSlider;
    if (slider == nullptr)
        return;

    const auto text = knobValueEditor.getText();
    editingSlider = nullptr;
    knobValueEditor.setVisible(false);

    if (applyValue)
        applyKnobCaptionText(*slider, text);

    repaint();
}

void NCompAudioProcessorEditor::applyKnobCaptionText(juce::Slider& slider, const juce::String& text)
{
    const auto trimmed = text.trim();
    if (trimmed.isEmpty())
        return;

    const double nextVal = slider.valueFromTextFunction != nullptr ? slider.valueFromTextFunction(trimmed)
                                                                   : trimmed.getDoubleValue();
    const double clamped = juce::jlimit(slider.getMinimum(), slider.getMaximum(), nextVal);

    if (auto* param = processor.getState().getParameter(slider.getProperties()["paramId"].toString()))
    {
        param->beginChangeGesture();
        slider.setValue(clamped, juce::sendNotificationSync);
        param->endChangeGesture();
    }
    else
    {
        slider.setValue(clamped, juce::sendNotificationSync);
    }
}

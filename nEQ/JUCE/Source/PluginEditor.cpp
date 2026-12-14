#include "PluginEditor.h"

#include <cmath>
#include "NBundleLookAndFeel.h"

namespace
{
constexpr int kBaseWidth = 1120;
constexpr int kBaseHeight = 680;
constexpr float kRotaryStart = juce::degreesToRadians(-138.0f);
constexpr float kRotaryEnd = juce::degreesToRadians(138.0f);

const juce::Colour kBgChassis     = nbundle::theme::kBgObsidian;
const juce::Colour kBgHeader      = nbundle::theme::kBgHeader;
const juce::Colour kBgCard        = nbundle::theme::kCardBg;
const juce::Colour kBgSubCard     = nbundle::theme::kCtrlBg;
const juce::Colour kBgOled        = nbundle::theme::kSurfaceWell;
const juce::Colour kBorderSubtle  = nbundle::theme::kCardBorder;
const juce::Colour kBorderStrong  = nbundle::theme::kBorderLight;
const juce::Colour kGold          = nbundle::theme::kGold;
const juce::Colour kGoldSoft      = nbundle::theme::kGold.darker(0.18f);
const juce::Colour kIceBlue       = nbundle::theme::kSky;
const juce::Colour kTextPrimary   = nbundle::theme::kTextMain;
const juce::Colour kTextSecondary = nbundle::theme::kTextMuted;
const juce::Colour kTextMuted     = nbundle::theme::kTextDim;
const juce::Colour kAmberDyn      = nbundle::theme::kAmber;
const juce::Colour kEmeraldDyn    = nbundle::theme::kEmerald;

const std::array<juce::Colour, 4> kBandColours {
    nbundle::theme::kCoral,   // LF  - Warm Copper
    nbundle::theme::kSky,     // LMF - Sapphire
    nbundle::theme::kEmerald, // HMF - Emerald
    nbundle::theme::kGold     // HF  - Champagne Gold
};

const std::array<const char*, 4> kBandNames { "LF", "LMF", "HMF", "HF" };
const std::array<float, 4> kScaleFactors { 0.75f, 1.0f, 1.25f, 1.5f };
const std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

juce::Rectangle<int> bandCardRect(int bandIdx)
{
    constexpr int startX = 196;
    constexpr int gap = 10;
    constexpr int cardW = 220;
    return { startX + bandIdx * (cardW + gap), 340, cardW, 326 };
}

juce::Rectangle<int> endFilterCardRect()
{
    return { 14, 340, 172, 326 };
}
} // namespace

// ============================================================================
// NEQLookAndFeel — Obsidian & Champagne Gold Hardware Styling
// ============================================================================
NEQLookAndFeel::NEQLookAndFeel()
{
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour::fromRGB(20, 24, 31));
    setColour(juce::PopupMenu::textColourId, kTextPrimary);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, kGold.withAlpha(0.22f));
    setColour(juce::PopupMenu::highlightedTextColourId, kGold);
}

void NEQLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                      float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                      juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                               static_cast<float>(width), static_cast<float>(height));
    const float size = juce::jmin(bounds.getWidth(), bounds.getHeight()) - 4.0f;
    const auto centre = bounds.getCentre();
    const float outerRadius = size * 0.5f;
    const float arcRadius = outerRadius - 2.0f;
    const float knobRadius = outerRadius - 7.0f;

    const auto accentStr = slider.getProperties()["accent"].toString();
    const auto accent = accentStr.isNotEmpty() ? juce::Colour::fromString(accentStr) : kGold;
    const bool bipolar = static_cast<bool>(slider.getProperties()["bipolar"]);
    const bool enabled = slider.isEnabled();
    const float alphaMul = enabled ? 1.0f : 0.35f;

    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const float midAngle = 0.5f * (rotaryStartAngle + rotaryEndAngle);

    // Background track arc
    juce::Path trackArc;
    trackArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(juce::Colours::white.withAlpha(0.08f * alphaMul));
    g.strokePath(trackArc, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Illuminated value arc
    juce::Path valueArc;
    if (bipolar)
    {
        const float a0 = juce::jmin(midAngle, angle);
        const float a1 = juce::jmax(midAngle, angle);
        if (a1 - a0 > 0.01f)
            valueArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, a0, a1, true);
    }
    else
    {
        if (angle - rotaryStartAngle > 0.01f)
            valueArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, angle, true);
    }
    g.setColour(accent.withAlpha(0.92f * alphaMul));
    g.strokePath(valueArc, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Drop shadow
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(centre.x - knobRadius, centre.y - knobRadius + 2.5f, knobRadius * 2.0f, knobRadius * 2.0f);

    // Machined anodized knob body
    juce::ColourGradient bodyGrad(juce::Colour::fromRGB(54, 59, 68),
                                  centre.x - knobRadius * 0.6f, centre.y - knobRadius * 0.8f,
                                  juce::Colour::fromRGB(22, 25, 30),
                                  centre.x + knobRadius * 0.6f, centre.y + knobRadius * 0.9f,
                                  false);
    g.setGradientFill(bodyGrad);
    g.fillEllipse(centre.x - knobRadius, centre.y - knobRadius, knobRadius * 2.0f, knobRadius * 2.0f);

    // Subtle specular rim
    g.setColour(juce::Colours::white.withAlpha(0.14f * alphaMul));
    g.drawEllipse(centre.x - knobRadius + 0.5f, centre.y - knobRadius + 0.5f,
                  knobRadius * 2.0f - 1.0f, knobRadius * 2.0f - 1.0f, 1.0f);

    // Inner recessed cap
    const float capR = knobRadius * 0.72f;
    juce::ColourGradient capGrad(juce::Colour::fromRGB(36, 40, 48),
                                 centre.x, centre.y - capR,
                                 juce::Colour::fromRGB(24, 27, 33),
                                 centre.x, centre.y + capR,
                                 false);
    g.setGradientFill(capGrad);
    g.fillEllipse(centre.x - capR, centre.y - capR, capR * 2.0f, capR * 2.0f);

    // Crisp pointer indicator
    juce::Path pointer;
    pointer.startNewSubPath(0.0f, -knobRadius * 0.25f);
    pointer.lineTo(0.0f, -knobRadius * 0.86f);
    g.setColour(enabled ? kTextPrimary : kTextMuted);
    g.strokePath(pointer,
                 juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                 juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
}

void NEQLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                          const juce::Colour&, bool highlighted, bool down)
{
    auto area = button.getLocalBounds().toFloat().reduced(0.5f);
    const bool active = button.getToggleState();
    const bool isGoldPill = static_cast<bool>(button.getProperties()["goldPill"]);
    const auto customAccentStr = button.getProperties()["accent"].toString();
    const auto accent = customAccentStr.isNotEmpty() ? juce::Colour::fromString(customAccentStr) : kGold;

    if (active)
    {
        if (isGoldPill)
        {
            g.setColour(accent);
            g.fillRoundedRectangle(area, 4.0f);
        }
        else
        {
            g.setColour(accent.withAlpha(0.18f));
            g.fillRoundedRectangle(area, 4.0f);
            g.setColour(accent.withAlpha(0.9f));
            g.drawRoundedRectangle(area, 4.0f, 1.1f);
        }
    }
    else
    {
        g.setColour(down ? juce::Colour::fromRGB(38, 43, 52)
                         : (highlighted ? juce::Colour::fromRGB(34, 39, 48) : juce::Colour::fromRGB(26, 30, 38)));
        g.fillRoundedRectangle(area, 4.0f);
        g.setColour(kBorderSubtle);
        g.drawRoundedRectangle(area, 4.0f, 1.0f);
    }
}

void NEQLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                      bool highlighted, bool down)
{
    auto area = button.getLocalBounds().toFloat().reduced(0.5f);
    const bool active = button.getToggleState();
    const bool isPower = static_cast<bool>(button.getProperties()["powerBtn"]);
    const auto customAccentStr = button.getProperties()["accent"].toString();
    const auto accent = customAccentStr.isNotEmpty() ? juce::Colour::fromString(customAccentStr) : kGold;

    if (isPower)
    {
        g.setColour(active ? kGold : juce::Colour::fromRGB(32, 36, 44));
        g.fillRoundedRectangle(area, 6.0f);
        g.setColour(active ? kGold.brighter(0.2f) : kBorderStrong);
        g.drawRoundedRectangle(area, 6.0f, 1.0f);

        const auto c = area.getCentre();
        const float r = juce::jmin(area.getWidth(), area.getHeight()) * 0.28f;
        juce::Path icon;
        icon.addCentredArc(c.x, c.y + 0.5f, r, r, 0.0f, 0.6f, juce::MathConstants<float>::twoPi - 0.6f, true);
        g.setColour(active ? juce::Colour::fromRGB(18, 20, 24) : kTextSecondary);
        g.strokePath(icon, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.drawLine(c.x, c.y - r - 1.5f, c.x, c.y - 1.0f, 2.0f);
        return;
    }

    const bool isGoldPill = static_cast<bool>(button.getProperties()["goldPill"]);
    if (active)
    {
        if (isGoldPill)
        {
            g.setColour(accent);
            g.fillRoundedRectangle(area, 4.0f);
        }
        else
        {
            g.setColour(accent.withAlpha(0.18f));
            g.fillRoundedRectangle(area, 4.0f);
            g.setColour(accent.withAlpha(0.95f));
            g.drawRoundedRectangle(area, 4.0f, 1.1f);
        }
    }
    else
    {
        g.setColour(down ? juce::Colour::fromRGB(38, 43, 52)
                         : (highlighted ? juce::Colour::fromRGB(34, 39, 48) : juce::Colour::fromRGB(26, 30, 38)));
        g.fillRoundedRectangle(area, 4.0f);
        g.setColour(kBorderSubtle);
        g.drawRoundedRectangle(area, 4.0f, 1.0f);
    }

    g.setColour(active ? (isGoldPill ? juce::Colour::fromRGB(18, 20, 24) : accent.brighter(0.15f))
                       : kTextSecondary);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, 1);
}

// ============================================================================
// EqOledDisplay — Interactive Mastering EQ Curve + Live RTA + Dynamic Curve
// ============================================================================
EqOledDisplay::EqOledDisplay(NEQAudioProcessor& proc, std::function<int()> getEditPathFn)
    : processor(proc), getEditPath(std::move(getEditPathFn))
{
    preSpectrumDb.fill(-90.0f);
    postSpectrumDb.fill(-90.0f);
}

juce::Rectangle<float> EqOledDisplay::getPlotArea() const noexcept
{
    return getLocalBounds().toFloat().reduced(34.0f, 22.0f).withTrimmedRight(10.0f).withTrimmedBottom(6.0f);
}

float EqOledDisplay::freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept
{
    constexpr float minF = 18.0f;
    constexpr float maxF = 24000.0f;
    const float norm = std::log(juce::jlimit(minF, maxF, freqHz) / minF) / std::log(maxF / minF);
    return plot.getX() + norm * plot.getWidth();
}

float EqOledDisplay::xToFreq(float x, juce::Rectangle<float> plot) const noexcept
{
    constexpr float minF = 18.0f;
    constexpr float maxF = 24000.0f;
    const float norm = juce::jlimit(0.0f, 1.0f, (x - plot.getX()) / juce::jmax(1.0f, plot.getWidth()));
    return minF * std::pow(maxF / minF, norm);
}

float EqOledDisplay::dbToY(float db, juce::Rectangle<float> plot) const noexcept
{
    const float norm = juce::jlimit(0.0f, 1.0f, (18.0f - db) / 36.0f);
    return plot.getY() + norm * plot.getHeight();
}

float EqOledDisplay::yToDb(float y, juce::Rectangle<float> plot) const noexcept
{
    const float norm = juce::jlimit(0.0f, 1.0f, (y - plot.getY()) / juce::jmax(1.0f, plot.getHeight()));
    return 18.0f - norm * 36.0f;
}

void EqOledDisplay::updateData(const NEQ::MeterSnapshot& meters)
{
    latestMeters = meters;

    if (showRta)
    {
        processor.getDsp().copyRtaBuffers(preRaw, postRaw);

        auto computeSpectrum = [&](const std::array<float, NEQ::Processor::kRtaFftSize>& src,
                                   std::array<float, NEQ::Processor::kRtaFftSize / 2>& dst)
        {
            fftWork.fill(0.0f);
            std::copy(src.begin(), src.end(), fftWork.begin());
            rtaWindow.multiplyWithWindowingTable(fftWork.data(), NEQ::Processor::kRtaFftSize);
            rtaFft.performFrequencyOnlyForwardTransform(fftWork.data());

            constexpr float norm = 2.0f / static_cast<float>(NEQ::Processor::kRtaFftSize);
            for (size_t i = 0; i < dst.size(); ++i)
            {
                const float mag = fftWork[i] * norm;
                const float db = juce::Decibels::gainToDecibels(mag, -90.0f);
                const float smooth = (db > dst[i]) ? 0.45f : 0.14f;
                dst[i] = dst[i] + smooth * (db - dst[i]);
            }
        };

        computeSpectrum(preRaw, preSpectrumDb);
        computeSpectrum(postRaw, postSpectrumDb);
    }

    repaint();
}

void EqOledDisplay::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(kBgOled);
    g.fillRoundedRectangle(bounds, 7.0f);

    // Subtle OLED glass vignette
    juce::ColourGradient oledGrad(juce::Colour::fromRGBA(255, 255, 255, 7), bounds.getTopLeft(),
                                  juce::Colours::transparentBlack, bounds.getBottomLeft(), false);
    g.setGradientFill(oledGrad);
    g.fillRoundedRectangle(bounds, 7.0f);

    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);

    const auto plot = getPlotArea();
    const auto params = NEQ::Processor::readParameters(processor.getState());
    const double fs = processor.getActiveSampleRate();
    const int editPath = getEditPath();

    // Frequency grid lines
    constexpr std::array<float, 10> gridFreqs { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
    constexpr std::array<const char*, 10> gridLabels { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
    g.setFont(juce::FontOptions(9.5f, juce::Font::plain));

    for (size_t i = 0; i < gridFreqs.size(); ++i)
    {
        const float x = freqToX(gridFreqs[i], plot);
        g.setColour(juce::Colours::white.withAlpha(0.055f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        g.setColour(kTextMuted);
        g.drawText(gridLabels[i], juce::roundToInt(x - 16), juce::roundToInt(plot.getBottom() + 2), 32, 14, juce::Justification::centred);
    }

    // dB grid lines
    constexpr std::array<float, 7> gridDbs { -15.0f, -10.0f, -5.0f, 0.0f, 5.0f, 10.0f, 15.0f };
    for (float db : gridDbs)
    {
        const float y = dbToY(db, plot);
        g.setColour(db == 0.0f ? juce::Colours::white.withAlpha(0.14f) : juce::Colours::white.withAlpha(0.05f));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
        g.setColour(kTextMuted);
        const juce::String lbl = (db > 0.0f ? "+" : "") + juce::String(static_cast<int>(db));
        g.drawText(lbl, 4, juce::roundToInt(y - 6), 26, 12, juce::Justification::centredRight);
    }

    // Clip all curves & RTA to plot area
    g.saveState();
    g.reduceClipRegion(plot.toNearestInt());

    // Live RTA Spectrum (Pre = slate, Post = warm champagne)
    if (showRta)
    {
        auto drawRta = [&](const std::array<float, NEQ::Processor::kRtaFftSize / 2>& spec, juce::Colour fillCol, juce::Colour strokeCol)
        {
            juce::Path path;
            bool started = false;
            const int numBins = static_cast<int>(spec.size());
            const float binHz = static_cast<float>(fs) / static_cast<float>(NEQ::Processor::kRtaFftSize);

            for (int px = 0; px < static_cast<int>(plot.getWidth()); px += 2)
            {
                const float x = plot.getX() + static_cast<float>(px);
                const float f = xToFreq(x, plot);
                const float binF = f / juce::jmax(1.0f, binHz);
                const int b0 = juce::jlimit(1, numBins - 2, static_cast<int>(binF));
                const float frac = binF - static_cast<float>(b0);
                // Add gentle +3 dB/oct visual tilt for musical mastering readability
                const float tiltDb = 3.0f * std::log2(juce::jmax(20.0f, f) / 1000.0f);
                const float db = juce::jmap(frac, spec[static_cast<size_t>(b0)], spec[static_cast<size_t>(b0 + 1)]) + tiltDb;
                const float norm = juce::jlimit(0.0f, 1.0f, (db + 78.0f) / 72.0f);
                const float y = plot.getBottom() - norm * plot.getHeight();

                if (!started)
                {
                    path.startNewSubPath(x, plot.getBottom());
                    path.lineTo(x, y);
                    started = true;
                }
                else
                {
                    path.lineTo(x, y);
                }
            }

            if (started)
            {
                juce::Path strokePath = path;
                path.lineTo(plot.getRight(), plot.getBottom());
                path.closeSubPath();
                g.setColour(fillCol);
                g.fillPath(path);
                g.setColour(strokeCol);
                g.strokePath(strokePath, juce::PathStrokeType(1.0f));
            }
        };

        drawRta(preSpectrumDb, juce::Colour::fromRGBA(130, 145, 170, 22), juce::Colour::fromRGBA(130, 145, 170, 55));
        drawRta(postSpectrumDb, kGold.withAlpha(0.11f), kGold.withAlpha(0.28f));
    }

    // Draw inactive path curve softly if unlinked or M/S
    const bool showDualCurves = params.midSideMode || !params.linkChannels;
    if (showDualCurves)
    {
        const int otherPath = 1 - editPath;
        juce::Path otherCurve;
        for (int px = 0; px <= static_cast<int>(plot.getWidth()); px += 2)
        {
            const float x = plot.getX() + static_cast<float>(px);
            const double f = static_cast<double>(xToFreq(x, plot));
            const double db = NEQ::Processor::computePathMagnitudeDb(
                params.path[static_cast<size_t>(otherPath)], params.eqModel, f, fs,
                &latestMeters.dynGainDb[static_cast<size_t>(otherPath)]);
            const float y = dbToY(static_cast<float>(db), plot);
            if (px == 0) otherCurve.startNewSubPath(x, y);
            else         otherCurve.lineTo(x, y);
        }
        g.setColour((otherPath == 0 ? kGold : kIceBlue).withAlpha(0.32f));
        g.strokePath(otherCurve, juce::PathStrokeType(1.4f));
    }

    // Draw Static Curve and Live Dynamic Curve for active edit path
    const auto& activePath = params.path[static_cast<size_t>(editPath)];
    const auto& activeDyn = latestMeters.dynGainDb[static_cast<size_t>(editPath)];
    const auto curveColour = (editPath == 0) ? kGold : kIceBlue;

    juce::Path staticCurve;
    juce::Path dynamicCurve;
    juce::Path fillArea;
    const float zeroY = dbToY(0.0f, plot);

    for (int px = 0; px <= static_cast<int>(plot.getWidth()); px += 2)
    {
        const float x = plot.getX() + static_cast<float>(px);
        const double f = static_cast<double>(xToFreq(x, plot));
        const double staticDb = NEQ::Processor::computePathMagnitudeDb(activePath, params.eqModel, f, fs, nullptr);
        const double dynDb = NEQ::Processor::computePathMagnitudeDb(activePath, params.eqModel, f, fs, &activeDyn);

        const float yS = dbToY(static_cast<float>(staticDb), plot);
        const float yD = dbToY(static_cast<float>(dynDb), plot);

        if (px == 0)
        {
            staticCurve.startNewSubPath(x, yS);
            dynamicCurve.startNewSubPath(x, yD);
            fillArea.startNewSubPath(x, zeroY);
            fillArea.lineTo(x, yD);
        }
        else
        {
            staticCurve.lineTo(x, yS);
            dynamicCurve.lineTo(x, yD);
            fillArea.lineTo(x, yD);
        }
    }

    fillArea.lineTo(plot.getRight(), zeroY);
    fillArea.closeSubPath();
    g.setColour(curveColour.withAlpha(0.10f));
    g.fillPath(fillArea);

    // Static reference curve (subtle dashed-like lower opacity if dynamic modulation active)
    g.setColour(curveColour.withAlpha(0.45f));
    g.strokePath(staticCurve, juce::PathStrokeType(1.3f));

    // Live Dynamic EQ curve (bright crisp trace)
    g.setColour(curveColour);
    g.strokePath(dynamicCurve, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Interactive Band Nodes + Dynamic Range Indicator Whiskers
    for (int b = 0; b < NEQ::params::bandCount; ++b)
    {
        const auto& bs = activePath.bands[static_cast<size_t>(b)];
        const float x = freqToX(bs.freqHz, plot);
        const float yStatic = dbToY(bs.gainDb, plot);
        const float dynOff = activeDyn[static_cast<size_t>(b)];
        const float yDyn = dbToY(bs.gainDb + dynOff, plot);
        const auto col = kBandColours[static_cast<size_t>(b)];

        // Dynamic range potential whisker (subtle vertical guide)
        if (bs.enabled && std::abs(bs.dynRangeDb) >= 0.1f)
        {
            const float yRangeEnd = dbToY(bs.gainDb + bs.dynRangeDb, plot);
            g.setColour(col.withAlpha(0.28f));
            g.drawLine(x, yStatic, x, yRangeEnd, 2.0f);

            // Live dynamic excursion bar
            if (std::abs(dynOff) > 0.05f)
            {
                g.setColour(dynOff < 0.0f ? kAmberDyn : kEmeraldDyn);
                g.drawLine(x, yStatic, x, yDyn, 3.0f);
            }
        }

        const float r = (draggedBand == b) ? 8.0f : 6.5f;
        g.setColour(bs.enabled ? col.withAlpha(0.25f) : kTextMuted.withAlpha(0.12f));
        g.fillEllipse(x - r - 3.0f, yStatic - r - 3.0f, (r + 3.0f) * 2.0f, (r + 3.0f) * 2.0f);

        g.setColour(bs.enabled ? kBgOled : kBgCard);
        g.fillEllipse(x - r, yStatic - r, r * 2.0f, r * 2.0f);

        g.setColour(bs.enabled ? col : kTextMuted);
        g.drawEllipse(x - r, yStatic - r, r * 2.0f, r * 2.0f, 2.0f);

        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        g.drawText(juce::String(b + 1), juce::roundToInt(x - r), juce::roundToInt(yStatic - r),
                   juce::roundToInt(r * 2.0f), juce::roundToInt(r * 2.0f), juce::Justification::centred);
    }

    g.restoreState();

    // Top status strip inside OLED
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    juce::String modeLabel = params.midSideMode
        ? (editPath == 0 ? "M/S  •  EDITING MID" : "M/S  •  EDITING SIDE")
        : (params.linkChannels ? "STEREO LINKED" : (editPath == 0 ? "DUAL MONO  •  EDITING LEFT" : "DUAL MONO  •  EDITING RIGHT"));
    g.setColour(curveColour.withAlpha(0.9f));
    g.drawText(modeLabel, 12, 4, 240, 14, juce::Justification::centredLeft);

    if (params.autoGain)
    {
        const juce::String agText = "AUTO " + juce::String(latestMeters.autoGainDb >= 0.0f ? "+" : "")
                                  + juce::String(latestMeters.autoGainDb, 1) + " dB";
        g.setColour(kGold);
        g.drawText(agText, juce::roundToInt(bounds.getWidth() - 180), 4, 110, 14, juce::Justification::centredRight);
    }

    // Active drag readout badge
    if (draggedBand >= 0 && draggedBand < NEQ::params::bandCount)
    {
        const auto& bs = activePath.bands[static_cast<size_t>(draggedBand)];
        const float dynOff = activeDyn[static_cast<size_t>(draggedBand)];
        const juce::String fStr = bs.freqHz >= 1000.0f ? juce::String(bs.freqHz / 1000.0f, 2) + " kHz"
                                                       : juce::String(juce::roundToInt(bs.freqHz)) + " Hz";
        juce::String tip = juce::String(kBandNames[static_cast<size_t>(draggedBand)]);
        if (bs.placement != NEQ::params::placeStereo)
            tip += " [" + juce::String(NEQ::params::kBandPlacementNames[static_cast<size_t>(bs.placement)]) + "]";
        tip += "  " + fStr + "  "
             + (bs.gainDb >= 0.0f ? "+" : "") + juce::String(bs.gainDb, 1) + " dB"
             + "  Q " + juce::String(bs.q, 2);
        if (std::abs(bs.dynRangeDb) >= 0.1f)
            tip += "  DYN " + juce::String(dynOff, 1) + " dB";

        auto tipRect = juce::Rectangle<float>(bounds.getCentreX() - 130.0f, 4.0f, 260.0f, 16.0f);
        g.setColour(juce::Colour::fromRGBA(18, 22, 28, 220));
        g.fillRoundedRectangle(tipRect, 4.0f);
        g.setColour(kBandColours[static_cast<size_t>(draggedBand)]);
        g.drawText(tip, tipRect.toNearestInt(), juce::Justification::centred);
    }
}

int EqOledDisplay::hitTestBand(juce::Point<float> pos, juce::Rectangle<float> plot) const noexcept
{
    const auto params = NEQ::Processor::readParameters(processor.getState());
    const auto& path = params.path[static_cast<size_t>(getEditPath())];
    int best = -1;
    float bestDist = 18.0f;

    for (int b = 0; b < NEQ::params::bandCount; ++b)
    {
        const auto& bs = path.bands[static_cast<size_t>(b)];
        const juce::Point<float> pt(freqToX(bs.freqHz, plot), dbToY(bs.gainDb, plot));
        const float d = pos.getDistanceFrom(pt);
        if (d < bestDist)
        {
            bestDist = d;
            best = b;
        }
    }
    return best;
}

void EqOledDisplay::setBandParam(int pathIdx, int bandIdx, float freqHz, float gainDb)
{
    auto& state = processor.getState();
    const auto ids = NEQ::params::idsForPath(pathIdx);
    const juce::String freqIds[4] { ids.lfFreq, ids.lmfFreq, ids.hmfFreq, ids.hfFreq };
    const juce::String gainIds[4] { ids.lfGain, ids.lmfGain, ids.hmfGain, ids.hfGain };

    auto setParam = [&](const juce::String& id, float val)
    {
        if (auto* p = state.getParameter(id))
            p->setValueNotifyingHost(p->convertTo0to1(val));
    };

    setParam(freqIds[bandIdx], freqHz);
    setParam(gainIds[bandIdx], gainDb);
}

void EqOledDisplay::adjustBandQOrDyn(int pathIdx, int bandIdx, float delta, bool adjustDyn)
{
    auto& state = processor.getState();
    const auto ids = NEQ::params::idsForPath(pathIdx);

    if (adjustDyn)
    {
        const juce::String dynIds[4] { ids.lfDynRange, ids.lmfDynRange, ids.hmfDynRange, ids.hfDynRange };
        if (auto* p = state.getParameter(dynIds[bandIdx]))
        {
            const float cur = p->convertFrom0to1(p->getValue());
            p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(-12.0f, 12.0f, cur + delta * 1.5f)));
        }
    }
    else
    {
        const juce::String qIds[4] { ids.lfQ, ids.lmfQ, ids.hmfQ, ids.hfQ };
        const float minQ = (bandIdx == 0 || bandIdx == 3) ? 0.4f : 0.2f;
        const float maxQ = (bandIdx == 0 || bandIdx == 3) ? 4.0f : 10.0f;
        if (auto* p = state.getParameter(qIds[bandIdx]))
        {
            const float cur = p->convertFrom0to1(p->getValue());
            p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(minQ, maxQ, cur * (1.0f + delta * 0.15f))));
        }
    }
}

void EqOledDisplay::toggleBandEnable(int pathIdx, int bandIdx)
{
    auto& state = processor.getState();
    const auto ids = NEQ::params::idsForPath(pathIdx);
    const juce::String enIds[4] { ids.lfEnable, ids.lmfEnable, ids.hmfEnable, ids.hfEnable };
    if (auto* p = state.getParameter(enIds[bandIdx]))
        p->setValueNotifyingHost(p->getValue() >= 0.5f ? 0.0f : 1.0f);
}

void EqOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    const int hit = hitTestBand(e.position, plot);
    if (hit < 0)
        return;

    if (e.mods.isRightButtonDown())
    {
        toggleBandEnable(getEditPath(), hit);
        return;
    }

    draggedBand = hit;
    repaint();
}

void EqOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (draggedBand < 0)
        return;

    const auto plot = getPlotArea();
    const float freq = xToFreq(e.position.x, plot);
    const float gain = juce::jlimit(-15.0f, 15.0f, yToDb(e.position.y, plot));
    setBandParam(getEditPath(), draggedBand, freq, gain);
    repaint();
}

void EqOledDisplay::mouseUp(const juce::MouseEvent&)
{
    draggedBand = -1;
    repaint();
}

void EqOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    const int hit = hitTestBand(e.position, plot);
    if (hit >= 0)
    {
        const auto params = NEQ::Processor::readParameters(processor.getState());
        const float curFreq = params.path[static_cast<size_t>(getEditPath())].bands[static_cast<size_t>(hit)].freqHz;
        setBandParam(getEditPath(), hit, curFreq, 0.0f);
    }
}

void EqOledDisplay::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto plot = getPlotArea();
    const int hit = hitTestBand(e.position, plot);
    if (hit >= 0)
        adjustBandQOrDyn(getEditPath(), hit, wheel.deltaY * 4.0f, e.mods.isAltDown());
}

// ============================================================================
// StereoLedMeter — Vertical Segmented Peak-Hold Mastering Meter
// ============================================================================
void StereoLedMeter::setLevels(float inL, float inR, float outL, float outR)
{
    auto smooth = [](float cur, float target)
    {
        return (target > cur) ? target : (cur - 1.2f);
    };
    auto hold = [](float cur, float target)
    {
        return (target > cur) ? target : (cur - 0.35f);
    };

    const float iL = juce::Decibels::gainToDecibels(inL, -60.0f);
    const float iR = juce::Decibels::gainToDecibels(inR, -60.0f);
    const float oL = juce::Decibels::gainToDecibels(outL, -60.0f);
    const float oR = juce::Decibels::gainToDecibels(outR, -60.0f);

    inDbL = juce::jmax(-60.0f, smooth(inDbL, iL));
    inDbR = juce::jmax(-60.0f, smooth(inDbR, iR));
    outDbL = juce::jmax(-60.0f, smooth(outDbL, oL));
    outDbR = juce::jmax(-60.0f, smooth(outDbR, oR));

    peakInL = juce::jmax(-60.0f, hold(peakInL, iL));
    peakInR = juce::jmax(-60.0f, hold(peakInR, iR));
    peakOutL = juce::jmax(-60.0f, hold(peakOutL, oL));
    peakOutR = juce::jmax(-60.0f, hold(peakOutR, oR));
    repaint();
}

void StereoLedMeter::drawBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb)
{
    g.setColour(kBgOled);
    g.fillRoundedRectangle(r, 2.0f);

    constexpr int segments = 28;
    const float segH = (r.getHeight() - 4.0f) / static_cast<float>(segments);

    for (int i = 0; i < segments; ++i)
    {
        const float frac = static_cast<float>(i) / static_cast<float>(segments - 1);
        const float segDb = -54.0f + frac * 57.0f; // -54 dB to +3 dB
        const float y = r.getBottom() - 2.0f - static_cast<float>(i + 1) * segH;
        const auto segRect = juce::Rectangle<float>(r.getX() + 1.0f, y + 0.5f, r.getWidth() - 2.0f, segH - 1.2f);

        juce::Colour col = kEmeraldDyn;
        if (segDb >= -0.5f)      col = juce::Colour::fromRGB(235, 76, 76);
        else if (segDb >= -6.0f) col = kGold;

        const bool lit = (levelDb >= segDb) || (std::abs(peakDb - segDb) < 2.2f && peakDb > -52.0f);
        g.setColour(lit ? col : col.withAlpha(0.10f));
        g.fillRect(segRect);
    }
}

void StereoLedMeter::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(kBgCard);
    g.fillRoundedRectangle(b, 6.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(b.reduced(0.5f), 6.0f, 1.0f);

    const float topY = 18.0f;
    const float barH = b.getHeight() - 36.0f;
    drawBar(g, { 6.0f, topY, 7.0f, barH }, inDbL, peakInL);
    drawBar(g, { 15.0f, topY, 7.0f, barH }, inDbR, peakInR);

    drawBar(g, { b.getWidth() - 22.0f, topY, 7.0f, barH }, outDbL, peakOutL);
    drawBar(g, { b.getWidth() - 13.0f, topY, 7.0f, barH }, outDbR, peakOutR);

    g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
    g.setColour(kTextMuted);
    g.drawText("IN", 2, juce::roundToInt(b.getHeight() - 16), 24, 12, juce::Justification::centred);
    g.drawText("OUT", juce::roundToInt(b.getWidth() - 26), juce::roundToInt(b.getHeight() - 16), 24, 12, juce::Justification::centred);
}

// ============================================================================
// NEQAudioProcessorEditor — Flagship Mastering Dynamic EQ Interface
// ============================================================================
NEQAudioProcessorEditor::NEQAudioProcessorEditor(NEQAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    setOpaque(true);

    auto& state = processor.getState();

    // Header bar
    powerButton.getProperties().set("powerBtn", true);
    addAndMakeVisible(powerButton);
    globalButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, NEQ::params::eqIn, powerButton));

    prevPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    nextPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(1); };
    presetDisplay.onClick = [this]
    {
        if (!presetBrowser) return;
        if (presetBrowser->isOpen()) presetBrowser->close();
        else presetBrowser->open();
    };
    savePresetBtn.onClick = [this] { savePresetDialog(); };

    slotABtn.getProperties().set("goldPill", true);
    slotBBtn.getProperties().set("goldPill", true);
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshHeaderState(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshHeaderState(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); };

    extScBtn.getProperties().set("accent", kIceBlue.toString());
    deltaBtn.getProperties().set("accent", kAmberDyn.toString());
    clipBtn.getProperties().set("accent", juce::Colour::fromRGB(235, 92, 92).toString());
    globalButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, NEQ::params::extSc, extScBtn));
    globalButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, NEQ::params::delta, deltaBtn));
    globalButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, NEQ::params::softClip, clipBtn));

    phaseBtn.onClick = [this]
    {
        if (auto* param = processor.getState().getParameter(NEQ::params::phaseMode))
        {
            const int cur = juce::roundToInt(param->convertFrom0to1(param->getValue()));
            const int next = (cur + 1) % NEQ::params::kPhaseModeCount;
            param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(next)));
            refreshHeaderState();
        }
    };

    linResBtn.getProperties().set("accent", kGold.toString());
    linResBtn.onClick = [this]
    {
        if (auto* param = processor.getState().getParameter(NEQ::params::linPhaseRes))
        {
            const int cur = juce::roundToInt(param->convertFrom0to1(param->getValue()));
            const int next = (cur + 1) % NEQ::params::kLinPhaseResCount;
            param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(next)));
            refreshHeaderState();
        }
    };

    osBtn.onClick = [this]
    {
        if (auto* param = processor.getState().getParameter(NEQ::params::oversampling))
        {
            const int cur = juce::roundToInt(param->convertFrom0to1(param->getValue()));
            const int next = (cur + 1) % NEQ::params::kOversamplingCount;
            param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(next)));
            refreshHeaderState();
        }
    };

    scaleBtn.onClick = [this]
    {
        applyUiScale((scaleIndex + 1) % static_cast<int>(kScaleFactors.size()));
    };

    for (auto* b : std::initializer_list<juce::Component*>{
             &prevPresetBtn, &presetDisplay, &nextPresetBtn, &savePresetBtn,
             &slotABtn, &copyABBtn, &slotBBtn, &undoBtn, &redoBtn, &extScBtn, &deltaBtn, &clipBtn,
             &phaseBtn, &linResBtn, &osBtn, &scaleBtn })
        addAndMakeVisible(*b);

    // OLED Display & RTA Toggle & Meter
    oledDisplay = std::make_unique<EqOledDisplay>(processor, [this] { return activeEditPath; });
    addAndMakeVisible(*oledDisplay);

    rtaToggleBtn.setClickingTogglesState(true);
    rtaToggleBtn.setToggleState(true, juce::dontSendNotification);
    rtaToggleBtn.onClick = [this] { oledDisplay->setShowRta(rtaToggleBtn.getToggleState()); };
    addAndMakeVisible(rtaToggleBtn);
    addAndMakeVisible(ledMeter);

    // Topology Buttons (6)
    for (int i = 0; i < NEQ::params::kEqModelCount; ++i)
    {
        auto& btn = modelButtons[static_cast<size_t>(i)];
        btn.setButtonText(NEQ::params::kEqModelNames[static_cast<size_t>(i)]);
        btn.onClick = [this, i]
        {
            if (auto* param = processor.getState().getParameter(NEQ::params::eqModel))
                param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(i)));
            refreshHeaderState();
            repaint();
        };
        addAndMakeVisible(btn);
    }

    // Routing & Global Toggles
    linkBtn.getProperties().set("goldPill", true);
    msModeBtn.getProperties().set("accent", kIceBlue.toString());
    autoGainBtn.getProperties().set("accent", kEmeraldDyn.toString());
    blackBtn.getProperties().set("accent", kAmberDyn.toString());
    pathABtn.getProperties().set("goldPill", true);
    pathBBtn.getProperties().set("goldPill", true);
    pathBBtn.getProperties().set("accent", kIceBlue.toString());

    pathABtn.onClick = [this]
    {
        activeEditPath = 0;
        rebuildPathAttachments();
        refreshHeaderState();
    };
    pathBBtn.onClick = [this]
    {
        activeEditPath = 1;
        rebuildPathAttachments();
        refreshHeaderState();
    };

    for (auto* c : std::initializer_list<juce::Component*>{ &msModeBtn, &linkBtn, &autoGainBtn, &blackBtn, &pathABtn, &pathBBtn })
        addAndMakeVisible(*c);

    globalButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, NEQ::params::msMode, msModeBtn));
    globalButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, NEQ::params::linkChannels, linkBtn));
    globalButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, NEQ::params::autoGain, autoGainBtn));

    // Global Knobs
    configureRotary(inputGainSlider, kGold.toString(), true, 0.0);
    configureRotary(outputGainSlider, kGold.toString(), true, 0.0);
    configureRotary(driveSlider, kAmberDyn.toString(), false, 0.0);
    configureRotary(widthSlider, kIceBlue.toString(), true, 100.0);

    for (auto* s : { &inputGainSlider, &outputGainSlider, &driveSlider, &widthSlider })
        addAndMakeVisible(*s);

    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::inputGain, inputGainSlider));
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::outputGain, outputGainSlider));
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::drive, driveSlider));
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::stereoWidth, widthSlider));

    // HPF / LPF End Filters
    configureRotary(hpfFreqSlider, kTextPrimary.toString(), false, 25.0);
    configureRotary(lpfFreqSlider, kTextPrimary.toString(), false, 22000.0);
    hpfSlopeBtn.onClick = [this]
    {
        const auto ids = NEQ::params::idsForPath(activeEditPath);
        if (auto* param = processor.getState().getParameter(ids.hpfSlope))
        {
            const int cur = juce::roundToInt(param->convertFrom0to1(param->getValue()));
            param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>((cur + 1) % NEQ::params::kSlopeCount)));
            refreshHeaderState();
        }
    };
    lpfSlopeBtn.onClick = [this]
    {
        const auto ids = NEQ::params::idsForPath(activeEditPath);
        if (auto* param = processor.getState().getParameter(ids.lpfSlope))
        {
            const int cur = juce::roundToInt(param->convertFrom0to1(param->getValue()));
            param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>((cur + 1) % NEQ::params::kSlopeCount)));
            refreshHeaderState();
        }
    };
    for (auto* c : std::initializer_list<juce::Component*>{ &hpfEnableBtn, &hpfFreqSlider, &hpfSlopeBtn, &lpfEnableBtn, &lpfFreqSlider, &lpfSlopeBtn })
        addAndMakeVisible(*c);

    // 4 Parametric + Dynamic EQ Bands
    const std::array<double, 4> defFreqs { 80.0, 450.0, 2400.0, 8000.0 };
    const std::array<double, 4> defQs    { 0.85, 1.0, 1.0, 0.90 };
    for (int b = 0; b < NEQ::params::bandCount; ++b)
    {
        auto& bc = bands[static_cast<size_t>(b)];
        const auto colStr = kBandColours[static_cast<size_t>(b)].toString();

        bc.enableButton.setButtonText("ON");
        bc.enableButton.getProperties().set("accent", colStr);
        bc.bellButton.setButtonText("BELL");
        bc.bellButton.getProperties().set("accent", colStr);
        bc.soloButton.getProperties().set("accent", kAmberDyn.toString());
        bc.soloButton.onClick = [this, b]
        {
            if (auto* param = processor.getState().getParameter(NEQ::params::soloBand))
            {
                const int cur = juce::roundToInt(param->convertFrom0to1(param->getValue()));
                const int next = (cur == b + 1) ? 0 : (b + 1);
                param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(next)));
                refreshHeaderState();
            }
        };

        bc.placeButton.getProperties().set("accent", kIceBlue.toString());
        bc.placeButton.onClick = [this, b]
        {
            const auto ids = NEQ::params::idsForPath(activeEditPath);
            const juce::String placeIds[4] { ids.lfPlace, ids.lmfPlace, ids.hmfPlace, ids.hfPlace };
            if (auto* param = processor.getState().getParameter(placeIds[b]))
            {
                const int cur = juce::roundToInt(param->convertFrom0to1(param->getValue()));
                const int next = (cur + 1) % NEQ::params::kBandPlacementCount;
                param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(next)));
                refreshHeaderState();
            }
        };

        configureRotary(bc.gainSlider, colStr, true, 0.0);
        configureRotary(bc.freqSlider, colStr, false, defFreqs[static_cast<size_t>(b)]);
        configureRotary(bc.qSlider, colStr, false, defQs[static_cast<size_t>(b)]);
        configureRotary(bc.dynThreshSlider, kAmberDyn.toString(), false, -18.0);
        configureRotary(bc.dynRangeSlider, kEmeraldDyn.toString(), true, 0.0);

        addAndMakeVisible(bc.enableButton);
        addAndMakeVisible(bc.soloButton);
        addAndMakeVisible(bc.placeButton);
        addAndMakeVisible(bc.gainSlider);
        addAndMakeVisible(bc.freqSlider);
        addAndMakeVisible(bc.qSlider);
        addAndMakeVisible(bc.dynThreshSlider);
        addAndMakeVisible(bc.dynRangeSlider);

        if (b == 0 || b == 3)
            addAndMakeVisible(bc.bellButton);
    }

    // Unified Overlay Preset Browser (added last so it renders on top)
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName = "nEQ";
        adapter.filePatterns = "*.neqpreset;*.xml";
        adapter.getUserDirectory = [] { return getUserPresetDir(); };
        adapter.listPresets = []
        {
            std::vector<nbundle::PresetEntry> entries;
            const auto& factory = NEQ::presets::kFactoryPresets;
            entries.reserve(factory.size() + 16);
            for (size_t i = 0; i < factory.size(); ++i)
            {
                nbundle::PresetEntry e;
                e.key = "factory:" + juce::String(static_cast<int>(i));
                e.name = factory[i].name;
                e.category = nbundle::cleanCategoryName(factory[i].category);
                e.isUser = false;
                e.factoryIndex = static_cast<int>(i);
                entries.push_back(std::move(e));
            }
            const auto userDir = getUserPresetDir();
            if (userDir.isDirectory())
            {
                auto files = userDir.findChildFiles(juce::File::findFiles, true, "*.neqpreset;*.xml");
                files.sort();
                for (const auto& f : files)
                {
                    nbundle::PresetEntry e;
                    e.key = "user:" + f.getFullPathName();
                    e.name = f.getFileNameWithoutExtension();
                    e.category = "User";
                    e.isUser = true;
                    e.file = f;
                    entries.push_back(std::move(e));
                }
            }
            return entries;
        };
        adapter.getCurrentKey = [this]() -> juce::String
        {
            if (currentUserPresetPath.isNotEmpty())
                return "user:" + currentUserPresetPath;
            return "factory:" + juce::String(processor.getCurrentProgram());
        };
        adapter.loadPreset = [this](const nbundle::PresetEntry& entry, juce::String& statusOut) -> bool
        {
            if (entry.isUser)
            {
                if (processor.loadPresetFromFile(entry.file))
                {
                    currentUserPresetPath = entry.file.getFullPathName();
                    statusOut = "Loaded user preset: " + entry.name;
                    return true;
                }
                statusOut = "Failed to load preset file.";
                return false;
            }
            currentUserPresetPath.clear();
            processor.setCurrentProgram(entry.factoryIndex);
            statusOut = "Loaded: " + entry.name + " (" + entry.category + ")";
            return true;
        };
        adapter.onSaveAs = [this] { savePresetDialog(); };
        adapter.onInit = [this]
        {
            currentUserPresetPath.clear();
            processor.setCurrentProgram(0);
        };
        adapter.importPreset = [this](const juce::File& src, juce::String& statusOut) -> bool
        {
            auto dir = getUserPresetDir();
            dir.createDirectory();
            auto dest = dir.getChildFile(src.getFileName());
            if (src != dest)
                src.copyFileTo(dest);
            if (processor.loadPresetFromFile(dest))
            {
                currentUserPresetPath = dest.getFullPathName();
                statusOut = "Imported: " + dest.getFileNameWithoutExtension();
                return true;
            }
            statusOut = "Invalid nEQ preset file.";
            return false;
        };
        adapter.onPresetChanged = [this] { refreshHeaderState(); };

        presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
        addChildComponent(*presetBrowser);
    }

    rebuildPathAttachments();
    refreshHeaderState();
    setSize(kBaseWidth, kBaseHeight);
    applyUiScale(nbundle::nearestScaleIndex(nbundle::loadSavedUiScale("nEQ", 1.0f), kScaleFactors), false);
    startTimerHz(30);
}

NEQAudioProcessorEditor::~NEQAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void NEQAudioProcessorEditor::configureRotary(juce::Slider& s, const juce::String& accentHex, bool bipolar, double defaultVal)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setRotaryParameters(kRotaryStart, kRotaryEnd, true);
    s.setMouseDragSensitivity(160);
    s.setDoubleClickReturnValue(true, defaultVal);
    s.getProperties().set("accent", accentHex);
    s.getProperties().set("bipolar", bipolar);
}

void NEQAudioProcessorEditor::rebuildPathAttachments()
{
    pathSliderAttachments.clear();
    pathButtonAttachments.clear();

    auto& state = processor.getState();
    const auto ids = NEQ::params::idsForPath(activeEditPath);

    pathButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, ids.blackMode, blackBtn));
    pathButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, ids.hpfEnable, hpfEnableBtn));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hpfFreq, hpfFreqSlider));
    pathButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, ids.lpfEnable, lpfEnableBtn));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lpfFreq, lpfFreqSlider));

    // Band 0: LF
    pathButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, ids.lfEnable, bands[0].enableButton));
    pathButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, ids.lfBell, bands[0].bellButton));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lfGain, bands[0].gainSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lfFreq, bands[0].freqSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lfQ, bands[0].qSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lfDynThresh, bands[0].dynThreshSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lfDynRange, bands[0].dynRangeSlider));

    // Band 1: LMF
    pathButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, ids.lmfEnable, bands[1].enableButton));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lmfGain, bands[1].gainSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lmfFreq, bands[1].freqSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lmfQ, bands[1].qSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lmfDynThresh, bands[1].dynThreshSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.lmfDynRange, bands[1].dynRangeSlider));

    // Band 2: HMF
    pathButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, ids.hmfEnable, bands[2].enableButton));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hmfGain, bands[2].gainSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hmfFreq, bands[2].freqSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hmfQ, bands[2].qSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hmfDynThresh, bands[2].dynThreshSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hmfDynRange, bands[2].dynRangeSlider));

    // Band 3: HF
    pathButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, ids.hfEnable, bands[3].enableButton));
    pathButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, ids.hfBell, bands[3].bellButton));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hfGain, bands[3].gainSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hfFreq, bands[3].freqSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hfQ, bands[3].qSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hfDynThresh, bands[3].dynThreshSlider));
    pathSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, ids.hfDynRange, bands[3].dynRangeSlider));
}

void NEQAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = juce::jlimit(0, static_cast<int>(kScaleFactors.size()) - 1, newScaleIndex);
    const float sc = kScaleFactors[static_cast<size_t>(scaleIndex)];
    setScaleFactor(sc);
    setSize(kBaseWidth, kBaseHeight);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    if (persist)
        nbundle::saveUiScale("nEQ", sc);
}

juce::File NEQAudioProcessorEditor::getUserPresetDir()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("nBundle Audio")
        .getChildFile("nEQ")
        .getChildFile("Presets");
}

void NEQAudioProcessorEditor::savePresetDialog()
{
    auto dir = getUserPresetDir();
    dir.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser>("Save nEQ Preset", dir, "*.neqpreset");
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f != juce::File())
            {
                if (!f.hasFileExtension("neqpreset"))
                    f = f.withFileExtension("neqpreset");
                if (processor.savePresetToFile(f))
                {
                    currentUserPresetPath = f.getFullPathName();
                    if (presetBrowser)
                        presetBrowser->refresh();
                    refreshHeaderState();
                }
            }
        });
}

void NEQAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    juce::String cat;
    if (!isUser)
    {
        const int idx = processor.getCurrentProgram();
        if (idx >= 0 && idx < static_cast<int>(NEQ::presets::kFactoryPresets.size()))
            cat = nbundle::cleanCategoryName(NEQ::presets::kFactoryPresets[static_cast<size_t>(idx)].category);
    }
    presetDisplay.setContent(isUser ? "USER" : "FACTORY", processor.getCurrentPresetName(), cat, kGold);
}

void NEQAudioProcessorEditor::refreshHeaderState()
{
    const auto p = NEQ::Processor::readParameters(processor.getState());

    updatePresetDisplay();
    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);

    phaseBtn.setButtonText(NEQ::params::kPhaseModeNames[static_cast<size_t>(p.phaseMode)]);
    linResBtn.setButtonText(NEQ::params::kLinPhaseResNames[static_cast<size_t>(p.linPhaseRes)]);
    linResBtn.setToggleState(p.phaseMode == NEQ::params::phaseLinear, juce::dontSendNotification);
    linResBtn.setAlpha(p.phaseMode == NEQ::params::phaseLinear ? 1.0f : 0.45f);
    osBtn.setButtonText(NEQ::params::kOversamplingNames[static_cast<size_t>(p.oversamplingIndex)]);

    for (int i = 0; i < NEQ::params::kEqModelCount; ++i)
        modelButtons[static_cast<size_t>(i)].setToggleState(p.eqModel == i, juce::dontSendNotification);

    pathABtn.setButtonText(p.midSideMode ? "MID" : "L");
    pathBBtn.setButtonText(p.midSideMode ? "SIDE" : "R");
    if (p.linkChannels && !p.midSideMode && activeEditPath != 0)
    {
        activeEditPath = 0;
        rebuildPathAttachments();
    }
    pathABtn.setToggleState(activeEditPath == 0, juce::dontSendNotification);
    pathBBtn.setToggleState(activeEditPath == 1, juce::dontSendNotification);
    pathBBtn.setEnabled(p.midSideMode || !p.linkChannels);

    const auto& ap = p.path[static_cast<size_t>(activeEditPath)];
    hpfSlopeBtn.setButtonText(NEQ::params::kSlopeNames[static_cast<size_t>(ap.hpfSlope)]);
    lpfSlopeBtn.setButtonText(NEQ::params::kSlopeNames[static_cast<size_t>(ap.lpfSlope)]);

    for (int b = 0; b < NEQ::params::bandCount; ++b)
    {
        auto& bc = bands[static_cast<size_t>(b)];
        bc.soloButton.setToggleState(p.soloBand == b + 1, juce::dontSendNotification);

        const int place = ap.bands[static_cast<size_t>(b)].placement;
        bc.placeButton.setButtonText(NEQ::params::kBandPlacementNames[static_cast<size_t>(place)]);
        bc.placeButton.setToggleState(place != NEQ::params::placeStereo, juce::dontSendNotification);
        bc.placeButton.getProperties().set("accent", (place == NEQ::params::placeMid ? kGold : kIceBlue).toString());
    }
}

void NEQAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    ledMeter.setLevels(currentMeters.inPeakL, currentMeters.inPeakR, currentMeters.outPeakL, currentMeters.outPeakR);
    oledDisplay->updateData(currentMeters);
    refreshHeaderState();
    repaint();
}

juce::String NEQAudioProcessorEditor::fmtFreq(double hz)
{
    if (hz >= 10000.0) return juce::String(hz / 1000.0, 1) + " kHz";
    if (hz >= 1000.0)  return juce::String(hz / 1000.0, 2) + " kHz";
    return juce::String(juce::roundToInt(hz)) + " Hz";
}

juce::String NEQAudioProcessorEditor::fmtDb(double db, bool showPlus)
{
    const juce::String sign = (showPlus && db > 0.04) ? "+" : "";
    return sign + juce::String(db, 1) + " dB";
}

juce::String NEQAudioProcessorEditor::fmtQ(double q)
{
    return "Q " + juce::String(q, 2);
}

juce::String NEQAudioProcessorEditor::fmtPct(double pct)
{
    return juce::String(juce::roundToInt(pct)) + "%";
}

void NEQAudioProcessorEditor::drawKnobReadout(juce::Graphics& g, const juce::Slider& s,
                                              const juce::String& label, const juce::String& valueText)
{
    const auto b = s.getBounds();
    g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
    g.setColour(kTextMuted);
    g.drawText(label, b.getX() - 6, b.getY() - 13, b.getWidth() + 12, 12, juce::Justification::centred);

    g.setFont(juce::FontOptions(10.0f, juce::Font::plain));
    g.setColour(s.isEnabled() ? kTextPrimary : kTextMuted);
    g.drawText(valueText, b.getX() - 8, b.getBottom() + 1, b.getWidth() + 16, 13, juce::Justification::centred);
}

void NEQAudioProcessorEditor::drawBandCard(juce::Graphics& g, juce::Rectangle<int> area, int bandIndex,
                                           const juce::String& title, juce::Colour accent, float dynGainDb)
{
    const auto af = area.toFloat();
    g.setColour(kBgCard);
    g.fillRoundedRectangle(af, 7.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(af.reduced(0.5f), 7.0f, 1.0f);

    // Subtle top accent bar
    g.setColour(accent.withAlpha(0.85f));
    g.fillRoundedRectangle(af.getX() + 12.0f, af.getY() + 1.0f, af.getWidth() - 24.0f, 2.5f, 1.2f);

    // Band header title
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.setColour(accent);
    g.drawText(title, area.getX() + 12, area.getY() + 10, 52, 20, juce::Justification::centredLeft);

    // Lower Dynamic EQ recessed sub-panel
    auto dynPanel = juce::Rectangle<float>(af.getX() + 8.0f, af.getY() + 196.0f, af.getWidth() - 16.0f, 122.0f);
    g.setColour(kBgSubCard);
    g.fillRoundedRectangle(dynPanel, 5.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(dynPanel.reduced(0.5f), 5.0f, 1.0f);

    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.setColour(kTextSecondary);
    g.drawText("DYNAMIC EQ", static_cast<int>(dynPanel.getX()) + 8, static_cast<int>(dynPanel.getY()) + 5, 86, 13, juce::Justification::centredLeft);

    // Live Bipolar Dynamic Gain Meter Bar
    auto barRect = juce::Rectangle<float>(dynPanel.getX() + 92.0f, dynPanel.getY() + 8.0f, dynPanel.getWidth() - 102.0f, 7.0f);
    g.setColour(kBgOled);
    g.fillRoundedRectangle(barRect, 3.0f);
    const float midX = barRect.getCentreX();
    g.setColour(juce::Colours::white.withAlpha(0.18f));
    g.drawVerticalLine(juce::roundToInt(midX), barRect.getY(), barRect.getBottom());

    const float frac = juce::jlimit(-1.0f, 1.0f, dynGainDb / 12.0f);
    if (std::abs(frac) > 0.01f)
    {
        const float w = std::abs(frac) * (barRect.getWidth() * 0.5f);
        const float x0 = frac < 0.0f ? (midX - w) : midX;
        g.setColour(frac < 0.0f ? kAmberDyn : kEmeraldDyn);
        g.fillRoundedRectangle(x0, barRect.getY() + 1.0f, w, barRect.getHeight() - 2.0f, 2.0f);
    }

    // Readouts for this band's knobs
    const auto& bc = bands[static_cast<size_t>(bandIndex)];
    drawKnobReadout(g, bc.gainSlider, "GAIN", fmtDb(bc.gainSlider.getValue()));
    drawKnobReadout(g, bc.freqSlider, "FREQ", fmtFreq(bc.freqSlider.getValue()));
    drawKnobReadout(g, bc.qSlider, "Q", fmtQ(bc.qSlider.getValue()));

    drawKnobReadout(g, bc.dynThreshSlider, "THRESH", fmtDb(bc.dynThreshSlider.getValue(), false));
    drawKnobReadout(g, bc.dynRangeSlider, "RANGE", fmtDb(bc.dynRangeSlider.getValue()));
}

void NEQAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(kBgChassis);

    // Header Bar background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, getWidth(), 48);
    g.setColour(kBorderSubtle);
    g.drawHorizontalLine(48, 0.0f, static_cast<float>(getWidth()));

    // Wordmark
    g.setFont(juce::FontOptions(19.0f, juce::Font::bold));
    g.setColour(kTextPrimary);
    g.drawText("nEQ", 16, 7, 56, 20, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
    g.setColour(kGold);
    g.drawText("MASTERING", 16, 28, 72, 12, juce::Justification::centredLeft);

    // Right Control Deck Card (Topology + Global)
    auto rightCard = juce::Rectangle<float>(800.0f, 56.0f, 250.0f, 274.0f);
    g.setColour(kBgCard);
    g.fillRoundedRectangle(rightCard, 7.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(rightCard.reduced(0.5f), 7.0f, 1.0f);

    const auto p = NEQ::Processor::readParameters(processor.getState());
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.setColour(kTextSecondary);
    g.drawText("CIRCUIT TOPOLOGY", 812, 62, 140, 12, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
    g.setColour(kGold);
    g.drawText(NEQ::params::kEqModelDescriptions[static_cast<size_t>(p.eqModel)], 812, 74, 226, 12, juce::Justification::centredLeft);

    // Global Knob Readouts
    drawKnobReadout(g, inputGainSlider, "INPUT", fmtDb(inputGainSlider.getValue()));
    drawKnobReadout(g, outputGainSlider, "OUTPUT", fmtDb(outputGainSlider.getValue()));
    drawKnobReadout(g, driveSlider, "DRIVE", fmtPct(driveSlider.getValue()));
    drawKnobReadout(g, widthSlider, "WIDTH", fmtPct(widthSlider.getValue()));

    // End-Filters Card (HPF / LPF)
    const auto efRect = endFilterCardRect().toFloat();
    g.setColour(kBgCard);
    g.fillRoundedRectangle(efRect, 7.0f);
    g.setColour(kBorderSubtle);
    g.drawRoundedRectangle(efRect.reduced(0.5f), 7.0f, 1.0f);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.setColour(kTextSecondary);
    g.drawText("FILTERS", 26, 350, 120, 16, juce::Justification::centredLeft);

    drawKnobReadout(g, hpfFreqSlider, "HPF FREQ", fmtFreq(hpfFreqSlider.getValue()));
    drawKnobReadout(g, lpfFreqSlider, "LPF FREQ", fmtFreq(lpfFreqSlider.getValue()));

    // 4 Band Cards
    for (int b = 0; b < NEQ::params::bandCount; ++b)
    {
        const float dynDb = currentMeters.dynGainDb[static_cast<size_t>(activeEditPath)][static_cast<size_t>(b)];
        drawBandCard(g, bandCardRect(b), b, kBandNames[static_cast<size_t>(b)], kBandColours[static_cast<size_t>(b)], dynDb);
    }
}

void NEQAudioProcessorEditor::resized()
{
    // Header Bar (y = 10, h = 28)
    powerButton.setBounds(96, 10, 30, 28);
    prevPresetBtn.setBounds(136, 10, 24, 28);
    presetDisplay.setBounds(164, 10, 284, 28);
    nextPresetBtn.setBounds(452, 10, 24, 28);
    savePresetBtn.setBounds(484, 10, 48, 28);
    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseWidth, kBaseHeight);

    slotABtn.setBounds(546, 10, 26, 28);
    copyABBtn.setBounds(575, 10, 22, 28);
    slotBBtn.setBounds(600, 10, 26, 28);

    undoBtn.setBounds(640, 10, 48, 28);
    redoBtn.setBounds(692, 10, 48, 28);

    extScBtn.setBounds(750, 10, 50, 28);
    deltaBtn.setBounds(804, 10, 48, 28);
    clipBtn.setBounds(856, 10, 42, 28);
    phaseBtn.setBounds(902, 10, 42, 28);
    linResBtn.setBounds(948, 10, 44, 28);
    osBtn.setBounds(996, 10, 38, 28);
    scaleBtn.setBounds(1038, 10, 68, 28);

    // Upper Deck: OLED Display (14..790), Right Control Deck (800..1050), Stereo Meter (1058..1106)
    if (oledDisplay != nullptr)
        oledDisplay->setBounds(14, 56, 776, 274);
    rtaToggleBtn.setBounds(742, 62, 40, 18);
    ledMeter.setBounds(1058, 56, 48, 274);

    // Topology 2x3 buttons inside Right Deck
    for (int i = 0; i < NEQ::params::kEqModelCount; ++i)
    {
        const int col = i % 3;
        const int row = i / 3;
        modelButtons[static_cast<size_t>(i)].setBounds(812 + col * 77, 92 + row * 28, 72, 23);
    }

    // Routing toggles row
    msModeBtn.setBounds(812, 152, 46, 22);
    linkBtn.setBounds(862, 152, 46, 22);
    autoGainBtn.setBounds(912, 152, 46, 22);
    blackBtn.setBounds(962, 152, 36, 22);
    pathABtn.setBounds(1002, 152, 18, 22);
    pathBBtn.setBounds(1022, 152, 18, 22);

    // Global Knobs (row of 4 at bottom of Right Deck, or 2x2)
    inputGainSlider.setBounds(814, 194, 48, 48);
    outputGainSlider.setBounds(874, 194, 48, 48);
    driveSlider.setBounds(934, 194, 48, 48);
    widthSlider.setBounds(994, 194, 48, 48);

    // Shift pathABtn / pathBBtn to clean wide pills right below knobs
    pathABtn.setBounds(812, 276, 110, 22);
    pathBBtn.setBounds(928, 276, 110, 22);
    msModeBtn.setBounds(812, 152, 54, 22);
    linkBtn.setBounds(870, 152, 54, 22);
    autoGainBtn.setBounds(928, 152, 54, 22);
    blackBtn.setBounds(986, 152, 52, 22);

    // End Filters Card (14, 340, 172, 326)
    hpfEnableBtn.setBounds(26, 376, 68, 22);
    hpfSlopeBtn.setBounds(102, 376, 72, 22);
    hpfFreqSlider.setBounds(68, 418, 64, 64);

    lpfEnableBtn.setBounds(26, 520, 68, 22);
    lpfSlopeBtn.setBounds(102, 520, 72, 22);
    lpfFreqSlider.setBounds(68, 562, 64, 64);

    // 4 Band Cards
    for (int b = 0; b < NEQ::params::bandCount; ++b)
    {
        const auto card = bandCardRect(b);
        auto& bc = bands[static_cast<size_t>(b)];

        if (b == 0 || b == 3)
        {
            bc.placeButton.setBounds(card.getRight() - 144, card.getY() + 10, 30, 20);
            bc.enableButton.setBounds(card.getRight() - 110, card.getY() + 10, 30, 20);
            bc.soloButton.setBounds(card.getRight() - 76, card.getY() + 10, 24, 20);
            bc.bellButton.setBounds(card.getRight() - 48, card.getY() + 10, 38, 20);
        }
        else
        {
            bc.placeButton.setBounds(card.getRight() - 108, card.getY() + 10, 32, 20);
            bc.enableButton.setBounds(card.getRight() - 72, card.getY() + 10, 32, 20);
            bc.soloButton.setBounds(card.getRight() - 36, card.getY() + 10, 26, 20);
        }

        bc.gainSlider.setBounds(card.getX() + 14, card.getY() + 66, 60, 60);
        bc.freqSlider.setBounds(card.getX() + 80, card.getY() + 66, 60, 60);
        bc.qSlider.setBounds(card.getX() + 146, card.getY() + 66, 60, 60);

        // Dynamic EQ sub-panel knobs
        bc.dynThreshSlider.setBounds(card.getX() + 34, card.getY() + 236, 56, 56);
        bc.dynRangeSlider.setBounds(card.getX() + 130, card.getY() + 236, 56, 56);
    }
}

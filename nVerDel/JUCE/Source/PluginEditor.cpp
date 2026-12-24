#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseW = 1140;
constexpr int kBaseH = 600;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };
} // namespace

//==============================================================================
// VerDelOledDisplay
//==============================================================================
VerDelOledDisplay::VerDelOledDisplay(NVerDelAudioProcessor& proc)
    : processor(proc)
{
    routingBtn.setClickingTogglesState(false);
    routingBtn.getProperties().set("accent", "eab354");
    routingBtn.onClick = [this]
    {
        if (onRoutingClicked)
            onRoutingClicked();
    };
    addAndMakeVisible(routingBtn);

    for (int i = 0; i < NVerDel::params::kColorModeCount; ++i)
    {
        auto& btn = colorBtns[static_cast<size_t>(i)];
        btn.setButtonText(NVerDel::params::kColorModeNames[static_cast<size_t>(i)]);
        btn.setClickingTogglesState(false);
        btn.getProperties().set("accent", "4ea8e8");
        btn.onClick = [this, i]
        {
            if (onColorClicked)
                onColorClicked(i);
        };
        addAndMakeVisible(btn);
    }
}

void VerDelOledDisplay::updateData(const NVerDel::MeterSnapshot& meters)
{
    latestMeters = meters;
    revHistory = processor.getDsp().getRevHistory();
    echoHistory = processor.getDsp().getEchoHistory();

    auto& apvts = processor.getState();
    const int routing = nbundle::dsp::loadInt(apvts, NVerDel::params::kRouting, 0);
    const int colorMode = nbundle::dsp::loadInt(apvts, NVerDel::params::kColorMode, 1);

    routingBtn.setButtonText(routing == 0 ? "ECHO > REVERB"
                           : (routing == 1 ? "REVERB > ECHO" : "PARALLEL"));
    routingBtn.setToggleState(true, juce::dontSendNotification);
    routingBtn.getProperties().set("accent", routing == 0 ? "eab354"
                                           : (routing == 1 ? "4ea8e8" : "42c288"));

    for (int i = 0; i < NVerDel::params::kColorModeCount; ++i)
        colorBtns[static_cast<size_t>(i)].setToggleState(i == colorMode, juce::dontSendNotification);

    repaint();
}

void VerDelOledDisplay::resized()
{
    routingBtn.setBounds(10, 7, 134, 22);

    const int colorW = 64;
    const int gap = 4;
    const int startX = getWidth() - 10 - (colorW * 4 + gap * 3);
    for (int i = 0; i < NVerDel::params::kColorModeCount; ++i)
        colorBtns[static_cast<size_t>(i)].setBounds(startX + i * (colorW + gap), 7, colorW, 22);
}

juce::Rectangle<float> VerDelOledDisplay::getEqBox() const noexcept
{
    const auto bounds = getLocalBounds().toFloat();
    const auto plotArea = juce::Rectangle<float>(10.0f, 40.0f, bounds.getWidth() - 20.0f, bounds.getHeight() - 48.0f);
    const float echoZoneW = plotArea.getWidth() * 0.34f;
    const float revZoneW  = plotArea.getWidth() * 0.36f;
    const float eqZoneW   = plotArea.getWidth() * 0.24f;
    const auto echoZone = juce::Rectangle<float>(plotArea.getX(), plotArea.getY(), echoZoneW - 8.0f, plotArea.getHeight());
    const auto revZone  = juce::Rectangle<float>(echoZone.getRight() + 14.0f, plotArea.getY(), revZoneW - 8.0f, plotArea.getHeight());
    const auto eqZone   = juce::Rectangle<float>(revZone.getRight() + 14.0f, plotArea.getY(), eqZoneW - 8.0f, plotArea.getHeight());
    return eqZone.withTrimmedTop(18.0f).withTrimmedBottom(14.0f);
}

float VerDelOledDisplay::freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::log10(std::clamp(freqHz, 20.0f, 20000.0f) / 20.0f) / 3.0f;
    return plot.getX() + norm * plot.getWidth();
}

float VerDelOledDisplay::xToFreq(float x, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return 20.0f * std::pow(1000.0f, norm);
}

float VerDelOledDisplay::dbToY(float db, juce::Rectangle<float> plot, float minDb, float maxDb) const noexcept
{
    const float norm = std::clamp((db - minDb) / (maxDb - minDb), 0.0f, 1.0f);
    return plot.getBottom() - norm * plot.getHeight();
}

void VerDelOledDisplay::ensureColorEqCurrent() const noexcept
{
    auto& apvts = processor.getState();
    const int colorMode = nbundle::dsp::loadInt(apvts, NVerDel::params::kColorMode, 1);
    const float revHpf  = nbundle::dsp::loadFloat(apvts, NVerDel::params::kRevHpf, 80.0f);
    const float revLpf  = nbundle::dsp::loadFloat(apvts, NVerDel::params::kRevLpf, 12000.0f);
    const double curSr  = processor.getActiveSampleRate();

    if (colorMode != cachedColorMode
        || std::abs(revHpf - cachedRevHpf) > 0.05f
        || std::abs(revLpf - cachedRevLpf) > 0.05f
        || std::abs(curSr - cachedSr) > 1.0)
    {
        cachedColorEq.configure(curSr, colorMode, revHpf, revLpf);
        cachedColorMode = colorMode;
        cachedRevHpf = revHpf;
        cachedRevLpf = revLpf;
        cachedSr = curSr;
    }
}

void VerDelOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const auto eqBox = getEqBox();
    const auto pos = e.position;
    if (!eqBox.expanded(12.0f).contains(pos))
    {
        if (hoverEqHandle != 0)
        {
            hoverEqHandle = 0;
            setMouseCursor(juce::MouseCursor::NormalCursor);
            repaint();
        }
        return;
    }

    ensureColorEqCurrent();
    const float revHpf = cachedRevHpf;
    const float revLpf = cachedRevLpf;

    auto ptFor = [&](float freq) -> juce::Point<float>
    {
        const double mag = cachedColorEq.magnitudeAt(freq);
        const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
        return { freqToX(freq, eqBox), dbToY(db, eqBox, -18.0f, 6.0f) };
    };

    const float dHpf = pos.getDistanceFrom(ptFor(revHpf));
    const float dLpf = pos.getDistanceFrom(ptFor(revLpf));
    int newHover = 0;
    if (dHpf < 14.0f || dLpf < 14.0f)
        newHover = (dHpf <= dLpf) ? 1 : 2;

    if (newHover != hoverEqHandle)
    {
        hoverEqHandle = newHover;
        setMouseCursor(hoverEqHandle != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void VerDelOledDisplay::mouseExit(const juce::MouseEvent&)
{
    if (hoverEqHandle != 0 && activeEqHandle == 0)
    {
        hoverEqHandle = 0;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void VerDelOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto eqBox = getEqBox();
    if (!eqBox.expanded(12.0f).contains(e.position))
        return;

    auto& apvts = processor.getState();
    const float revHpf = nbundle::dsp::loadFloat(apvts, NVerDel::params::kRevHpf, 80.0f);
    const float revLpf = nbundle::dsp::loadFloat(apvts, NVerDel::params::kRevLpf, 12000.0f);
    const float hpfX = freqToX(revHpf, eqBox);
    const float lpfX = freqToX(revLpf, eqBox);

    activeEqHandle = (std::abs(e.position.x - hpfX) <= std::abs(e.position.x - lpfX)) ? 1 : 2;
    hoverEqHandle = activeEqHandle;
    const char* paramId = (activeEqHandle == 1) ? NVerDel::params::kRevHpf : NVerDel::params::kRevLpf;
    activeEqParam = apvts.getParameter(paramId);
    if (activeEqParam != nullptr)
        activeEqParam->beginChangeGesture();
    mouseDrag(e);
}

void VerDelOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (activeEqHandle == 0 || activeEqParam == nullptr)
        return;

    const auto eqBox = getEqBox();
    const float freq = xToFreq(e.position.x, eqBox);
    const float clamped = (activeEqHandle == 1)
        ? std::clamp(freq, 20.0f, 800.0f)
        : std::clamp(freq, 1000.0f, 20000.0f);
    activeEqParam->setValueNotifyingHost(activeEqParam->convertTo0to1(clamped));
    repaint();
}

void VerDelOledDisplay::mouseUp(const juce::MouseEvent&)
{
    if (activeEqParam != nullptr)
    {
        activeEqParam->endChangeGesture();
        activeEqParam = nullptr;
    }
    activeEqHandle = 0;
    repaint();
}

void VerDelOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED well
    drawOledFrame(g, bounds, kGold, 7.0f);
    ensureColorEqCurrent();

    // Header strip separator
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawHorizontalLine(34, 8.0f, bounds.getWidth() - 8.0f);

    auto& apvts = processor.getState();
    const int routing = nbundle::dsp::loadInt(apvts, NVerDel::params::kRouting, 0);
    const int colorMode = nbundle::dsp::loadInt(apvts, NVerDel::params::kColorMode, 1);
    const int revMode = nbundle::dsp::loadInt(apvts, NVerDel::params::kRevMode, 3);
    const int echoMode = nbundle::dsp::loadInt(apvts, NVerDel::params::kEchoMode, 0);
    const float revDecay = nbundle::dsp::loadFloat(apvts, NVerDel::params::kRevDecay, 2.8f);
    const float revPreDelay = nbundle::dsp::loadFloat(apvts, NVerDel::params::kRevPreDelay, 18.0f);
    const float revHpf = nbundle::dsp::loadFloat(apvts, NVerDel::params::kRevHpf, 80.0f);
    const float revLpf = nbundle::dsp::loadFloat(apvts, NVerDel::params::kRevLpf, 12000.0f);
    const float echoFb = nbundle::dsp::loadFloat(apvts, NVerDel::params::kEchoFeedback, 38.0f) * 0.01f;
    const float echoSpread = nbundle::dsp::loadFloat(apvts, NVerDel::params::kEchoSpread, 30.0f) * 0.01f;
    const int echoPitch = nbundle::dsp::loadInt(apvts, NVerDel::params::kEchoPitch, 0);
    const int echoPattern = nbundle::dsp::loadInt(apvts, NVerDel::params::kEchoPattern, 0);
    const float duckAmt = nbundle::dsp::loadFloat(apvts, NVerDel::params::kDuck, 15.0f);
    const bool freezeOn = nbundle::dsp::loadBool(apvts, NVerDel::params::kFreeze, false) || (revMode == 6);

    // Header status text between routingBtn and colorBtns
    {
        const juce::String revName = NVerDel::params::kRevModeNames[static_cast<size_t>(revMode)];
        const juce::String echoName = NVerDel::params::kEchoModeNames[static_cast<size_t>(echoMode)];
        const juce::String summary = "REV: " + revName
                                   + "  |  ECHO: " + echoName
                                   + " (" + nbundle::fmtMs(latestMeters.activeDelayMs) + ")"
                                   + (freezeOn ? "  |  FROZEN" : "");
        g.setFont(makeMonoFont(9.5f, true));
        g.setColour(freezeOn ? kCyan : kTextMain);
        g.drawFittedText(summary, 154, 7, getWidth() - 442, 22, juce::Justification::centredLeft, 1, 0.8f);
    }

    const auto plotArea = juce::Rectangle<float>(10.0f, 40.0f, bounds.getWidth() - 20.0f, bounds.getHeight() - 48.0f);
    const float echoZoneW = plotArea.getWidth() * 0.34f;
    const float revZoneW  = plotArea.getWidth() * 0.36f;
    const float eqZoneW   = plotArea.getWidth() * 0.24f;

    const auto echoZone = juce::Rectangle<float>(plotArea.getX(), plotArea.getY(), echoZoneW - 8.0f, plotArea.getHeight());
    const auto revZone  = juce::Rectangle<float>(echoZone.getRight() + 14.0f, plotArea.getY(), revZoneW - 8.0f, plotArea.getHeight());
    const auto eqZone   = juce::Rectangle<float>(revZone.getRight() + 14.0f, plotArea.getY(), eqZoneW - 8.0f, plotArea.getHeight());
    const auto duckZone = juce::Rectangle<float>(eqZone.getRight() + 12.0f, plotArea.getY(),
                                                 plotArea.getRight() - (eqZone.getRight() + 12.0f), plotArea.getHeight());

    // Zone dividers
    g.setColour(kCardBorder.withAlpha(0.55f));
    g.drawVerticalLine(juce::roundToInt(echoZone.getRight() + 7.0f), plotArea.getY() + 2.0f, plotArea.getBottom() - 2.0f);
    g.drawVerticalLine(juce::roundToInt(revZone.getRight() + 7.0f), plotArea.getY() + 2.0f, plotArea.getBottom() - 2.0f);
    g.drawVerticalLine(juce::roundToInt(eqZone.getRight() + 6.0f), plotArea.getY() + 2.0f, plotArea.getBottom() - 2.0f);

    //--------------------------------------------------------------------------
    // ZONE 1: Echo Taps + Spread Cloud + Pattern Groove
    //--------------------------------------------------------------------------
    {
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(kGold);
        g.drawText("ECHO TAPS & SPREAD", echoZone.getX(), echoZone.getY(), echoZone.getWidth() * 0.56f, 14.0f, juce::Justification::centredLeft);

        {
            juce::String tag = NVerDel::params::kEchoPatternNames[static_cast<size_t>(std::clamp(echoPattern, 0, NVerDel::params::kEchoPatternCount - 1))];
            if (echoPitch > 0 && echoPitch < NVerDel::params::kEchoPitchCount)
                tag += "  " + juce::String(NVerDel::params::kEchoPitchNames[static_cast<size_t>(echoPitch)]);
            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.setColour(echoPitch > 0 ? juce::Colour(0xffc78cff) : (echoPattern > 0 ? kCyan : kTextMuted));
            g.drawText(tag, echoZone.getX() + echoZone.getWidth() * 0.52f, echoZone.getY(),
                       echoZone.getWidth() * 0.48f, 14.0f, juce::Justification::centredRight);
        }

        const auto tapBox = echoZone.withTrimmedTop(18.0f).withTrimmedBottom(14.0f);
        g.setColour(kCardBorder.withAlpha(0.35f));
        g.drawHorizontalLine(juce::roundToInt(tapBox.getBottom()), tapBox.getX(), tapBox.getRight());

        constexpr int numTaps = 8;
        constexpr std::array<std::array<float, numTaps>, NVerDel::params::kEchoPatternCount> kVisualTapPos {{
            { 0.111f, 0.222f, 0.333f, 0.444f, 0.556f, 0.667f, 0.778f, 0.889f }, // STRAIGHT
            { 0.118f, 0.191f, 0.309f, 0.500f, 0.618f, 0.691f, 0.809f, 0.935f }, // GOLDEN
            { 0.167f, 0.333f, 0.417f, 0.500f, 0.667f, 0.833f, 0.900f, 0.955f }, // TRIPLET
            { 0.125f, 0.250f, 0.375f, 0.500f, 0.625f, 0.750f, 0.875f, 0.955f }  // CASCADE
        }};
        const auto& tapPos = kVisualTapPos[static_cast<size_t>(std::clamp(echoPattern, 0, NVerDel::params::kEchoPatternCount - 1))];
        const float livePulse = std::clamp(latestMeters.echoEnv * 2.4f, 0.25f, 1.0f);

        auto tapAmpFor = [&](int t) -> float
        {
            float base = std::pow(std::max(0.16f, echoFb), static_cast<float>(t)) * livePulse;
            if (echoPattern == 3) // CASCADE ascending 4-tap emphasis
                base *= (0.55f + 0.16f * static_cast<float>(t % 4));
            else if (echoPattern == 2 && (t % 4 == 2)) // TRIPLET shuffle accent
                base *= 0.78f;
            return std::clamp(base, 0.08f, 1.0f);
        };

        // Spread cloud halo behind taps
        if (echoSpread > 0.02f)
        {
            for (int t = 0; t < numTaps; ++t)
            {
                const float x = tapBox.getX() + tapBox.getWidth() * tapPos[static_cast<size_t>(t)];
                const float amp = tapAmpFor(t);
                const float h = amp * tapBox.getHeight() * 0.85f;
                const float radius = 6.0f + echoSpread * 18.0f * (0.4f + 0.6f * amp);
                g.setColour(kSky.withAlpha(0.08f + 0.10f * echoSpread));
                g.fillEllipse(x - radius, tapBox.getBottom() - h - radius * 0.35f, radius * 2.0f, radius * 0.9f);
            }
        }

        // Delay tap stems + caps
        for (int t = 0; t < numTaps; ++t)
        {
            const float x = tapBox.getX() + tapBox.getWidth() * tapPos[static_cast<size_t>(t)];
            const float amp = tapAmpFor(t);
            const float barH = std::max(4.0f, amp * tapBox.getHeight() * 0.88f);
            const float yTop = tapBox.getBottom() - barH;

            auto col = (t % 2 == 0) ? kGold : kGoldBright;
            if (echoPitch > 0 && t > 0)
            {
                const float pitchBlend = std::clamp(static_cast<float>(t) / 5.0f, 0.15f, 0.85f);
                const auto pitchCol = (echoPitch == 1 || echoPitch == 3) ? juce::Colour(0xffc78cff) : kCyan;
                col = col.interpolatedWith(pitchCol, pitchBlend);
            }
            g.setColour(col.withAlpha(0.85f - 0.05f * static_cast<float>(t)));
            g.fillRoundedRectangle(x - 3.0f, yTop, 6.0f, barH, 2.0f);

            // Stereo spread twin offsets
            if (echoSpread > 0.08f)
            {
                const float spreadDx = 4.0f + echoSpread * 7.0f;
                const float subH = barH * (0.35f + 0.45f * echoSpread);
                g.setColour(kCyan.withAlpha(0.45f));
                g.fillRoundedRectangle(x - spreadDx - 1.5f, tapBox.getBottom() - subH, 3.0f, subH, 1.0f);
                g.fillRoundedRectangle(x + spreadDx - 1.5f, tapBox.getBottom() - subH, 3.0f, subH, 1.0f);
            }
        }

        g.setFont(juce::Font(juce::FontOptions(9.0f)));
        g.setColour(kTextMuted);
        const float crossSend = nbundle::dsp::loadFloat(apvts, NVerDel::params::kCrossSend, 100.0f);
        const juce::String routeLabel = (routing == 0)
            ? ("Feeds -> Reverb (" + juce::String(juce::roundToInt(crossSend)) + "%)")
            : (routing == 1
                ? ("Fed by Reverb (" + juce::String(juce::roundToInt(crossSend)) + "%)")
                : "Parallel Output");
        g.drawText(routeLabel,
                   echoZone.getX(), echoZone.getBottom() - 12.0f, echoZone.getWidth(), 12.0f,
                   juce::Justification::centredLeft);
    }

    //--------------------------------------------------------------------------
    // ZONE 2: Reverb Decay Envelope + Live History
    //--------------------------------------------------------------------------
    {
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(kSky);
        g.drawText("REVERB ENVELOPE & TAIL", revZone.getX(), revZone.getY(), revZone.getWidth(), 14.0f, juce::Justification::centredLeft);

        const auto envBox = revZone.withTrimmedTop(18.0f).withTrimmedBottom(14.0f);
        g.setColour(kCardBorder.withAlpha(0.35f));
        g.drawHorizontalLine(juce::roundToInt(envBox.getBottom()), envBox.getX(), envBox.getRight());

        // Theoretical RT60 envelope curve
        const float preNorm = std::clamp(revPreDelay / 250.0f, 0.0f, 0.35f);
        const float decayNorm = std::clamp(revDecay / 10.0f, 0.1f, 1.0f);
        const bool isNonlin = (revMode == 7);

        juce::Path envPath;
        juce::Path envFill;
        const int steps = 48;
        for (int i = 0; i <= steps; ++i)
        {
            const float u = static_cast<float>(i) / static_cast<float>(steps);
            const float x = envBox.getX() + u * envBox.getWidth();
            float amp = 0.0f;
            if (u >= preNorm)
            {
                const float t = (u - preNorm) / std::max(0.05f, 1.0f - preNorm);
                if (freezeOn)
                    amp = 0.82f;
                else if (isNonlin)
                    amp = (t < 0.45f) ? (0.4f + 0.6f * (t / 0.45f)) : std::max(0.0f, 1.0f - (t - 0.45f) * 3.5f);
                else
                    amp = std::exp(-t * (3.2f / std::max(0.15f, decayNorm)));
            }
            const float y = envBox.getBottom() - amp * envBox.getHeight() * 0.86f;
            if (i == 0)
            {
                envPath.startNewSubPath(x, y);
                envFill.startNewSubPath(x, envBox.getBottom());
                envFill.lineTo(x, y);
            }
            else
            {
                envPath.lineTo(x, y);
                envFill.lineTo(x, y);
            }
        }
        envFill.lineTo(envBox.getRight(), envBox.getBottom());
        envFill.closeSubPath();

        const auto revCol = freezeOn ? kCyan : kSky;
        g.setColour(revCol.withAlpha(0.14f));
        g.fillPath(envFill);
        g.setColour(revCol.withAlpha(0.85f));
        g.strokePath(envPath, juce::PathStrokeType(1.8f));

        // Live scrolling tail history overlay
        juce::Path livePath;
        const int histN = NVerDel::Processor::kHistorySize;
        for (int i = 0; i < histN; ++i)
        {
            const float u = static_cast<float>(i) / static_cast<float>(histN - 1);
            const float x = envBox.getX() + u * envBox.getWidth();
            const float v = std::clamp(revHistory[static_cast<size_t>(i)] * 2.2f, 0.0f, 1.0f);
            const float y = envBox.getBottom() - v * envBox.getHeight() * 0.85f;
            if (i == 0) livePath.startNewSubPath(x, y);
            else        livePath.lineTo(x, y);
        }
        g.setColour(kGold.withAlpha(0.80f));
        g.strokePath(livePath, juce::PathStrokeType(1.3f));

        g.setFont(juce::Font(juce::FontOptions(9.0f)));
        g.setColour(kTextMuted);
        g.drawText("Pre: " + nbundle::fmtMs(revPreDelay) + "  |  Decay: " + juce::String(revDecay, 1) + " s",
                   revZone.getX(), revZone.getBottom() - 12.0f, revZone.getWidth(), 12.0f,
                   juce::Justification::centredLeft);
    }

    //--------------------------------------------------------------------------
    // ZONE 3: Color EQ & Tail Filter Curve
    //--------------------------------------------------------------------------
    {
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(kEmerald);
        g.drawText("COLOR & TAIL EQ", eqZone.getX(), eqZone.getY(), eqZone.getWidth(), 14.0f, juce::Justification::centredLeft);

        const auto eqBox = eqZone.withTrimmedTop(18.0f).withTrimmedBottom(14.0f);
        const float zeroY = dbToY(0.0f, eqBox, -18.0f, 6.0f);
        g.setColour(kCardBorder.withAlpha(0.45f));
        g.drawHorizontalLine(juce::roundToInt(zeroY), eqBox.getX(), eqBox.getRight());

        juce::Path eqPath;
        const int eqSteps = 44;
        for (int i = 0; i <= eqSteps; ++i)
        {
            const float u = static_cast<float>(i) / static_cast<float>(eqSteps);
            const double freq = 20.0 * std::pow(1000.0, static_cast<double>(u));
            const double mag = cachedColorEq.magnitudeAt(freq);
            const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
            const float x = freqToX(static_cast<float>(freq), eqBox);
            const float y = dbToY(db, eqBox, -18.0f, 6.0f);
            if (i == 0) eqPath.startNewSubPath(x, y);
            else        eqPath.lineTo(x, y);
        }
        drawGlowingPath(g, eqPath, kEmerald.withAlpha(0.92f), 1.8f, 0.22f);

        // Interactive HPF / LPF draggable handles
        auto drawEqHandle = [&](float freq, int handleId, const juce::Colour& col)
        {
            const double mag = cachedColorEq.magnitudeAt(freq);
            const float db = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, mag)));
            const float hx = freqToX(freq, eqBox);
            const float hy = dbToY(db, eqBox, -18.0f, 6.0f);
            const bool hot = (activeEqHandle == handleId || hoverEqHandle == handleId);
            if (hot)
            {
                g.setColour(col.withAlpha(0.28f));
                g.fillEllipse(hx - 8.0f, hy - 8.0f, 16.0f, 16.0f);
            }
            g.setColour(kCtrlBg);
            g.fillEllipse(hx - 4.5f, hy - 4.5f, 9.0f, 9.0f);
            g.setColour(hot ? kTextMain : col);
            g.drawEllipse(hx - 4.5f, hy - 4.5f, 9.0f, 9.0f, 1.6f);
        };
        drawEqHandle(revHpf, 1, kEmerald);
        drawEqHandle(revLpf, 2, kGold);

        g.setFont(juce::Font(juce::FontOptions(9.0f)));
        g.setColour(kTextMuted);
        g.drawText(nbundle::fmtFreq(revHpf) + " - " + nbundle::fmtFreq(revLpf),
                   eqZone.getX(), eqZone.getBottom() - 12.0f, eqZone.getWidth(), 12.0f,
                   juce::Justification::centredLeft);
    }

    //--------------------------------------------------------------------------
    // ZONE 4: Live Ducking GR Bar
    //--------------------------------------------------------------------------
    {
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kAmber);
        g.drawText("DUCK", duckZone.getX(), duckZone.getY(), duckZone.getWidth(), 12.0f, juce::Justification::centred);

        const auto barArea = duckZone.withTrimmedTop(16.0f).withTrimmedBottom(14.0f).withSizeKeepingCentre(12.0f, duckZone.getHeight() - 32.0f);
        g.setColour(kCtrlBg);
        g.fillRoundedRectangle(barArea, 2.0f);

        const float grNorm = std::clamp(latestMeters.duckGrDb / 18.0f, 0.0f, 1.0f);
        if (grNorm > 0.005f)
        {
            const float fillH = barArea.getHeight() * grNorm;
            g.setColour(kAmber);
            g.fillRoundedRectangle(barArea.getX(), barArea.getY(), barArea.getWidth(), fillH, 2.0f);
        }

        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(duckAmt > 0.5f ? kTextMain : kTextDim);
        g.drawText("-" + juce::String(latestMeters.duckGrDb, 1),
                   duckZone.getX(), duckZone.getBottom() - 12.0f, duckZone.getWidth(), 12.0f,
                   juce::Justification::centred);
    }
}

//==============================================================================
// NVerDelAudioProcessorEditor
//==============================================================================
NVerDelAudioProcessorEditor::NVerDelAudioProcessorEditor(NVerDelAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("solidOn", true);
    powerBtn.getProperties().set("accent", "eab354");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NVerDel::params::kPower, powerBtn);
    addAndMakeVisible(powerBtn);

    prevPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        const int idx = (processor.getCurrentProgram() - 1 + n) % n;
        processor.setCurrentProgram(idx);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        if (presetBrowser) presetBrowser->refresh();
    };
    addAndMakeVisible(prevPresetBtn);

    nextPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        const int idx = (processor.getCurrentProgram() + 1) % n;
        processor.setCurrentProgram(idx);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        if (presetBrowser) presetBrowser->refresh();
    };
    addAndMakeVisible(nextPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    freezeBtn.getProperties().set("accent", "42b8d4");
    freezeAtt = std::make_unique<ButtonAttachment>(apvts, NVerDel::params::kFreeze, freezeBtn);
    addAndMakeVisible(freezeBtn);

    mixLockBtn.getProperties().set("accent", "eab354");
    mixLockAtt = std::make_unique<ButtonAttachment>(apvts, NVerDel::params::kMixLock, mixLockBtn);
    addAndMakeVisible(mixLockBtn);

    killDryBtn.getProperties().set("accent", "e85a4a");
    killDryAtt = std::make_unique<ButtonAttachment>(apvts, NVerDel::params::kKillDry, killDryBtn);
    addAndMakeVisible(killDryBtn);

    clearBtn.getProperties().set("accent", "e85a4a");
    clearBtn.onClick = [this] { processor.getDsp().requestClearTails(); };
    addAndMakeVisible(clearBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<VerDelOledDisplay>(processor);
    oledDisplay->onRoutingClicked = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NVerDel::params::kRouting, 0);
        nbundle::dsp::setParamPlain(st, NVerDel::params::kRouting, static_cast<float>((cur + 1) % 3));
    };
    oledDisplay->onColorClicked = [this](int colorIdx)
    {
        nbundle::dsp::setParamPlain(processor.getState(), NVerDel::params::kColorMode, static_cast<float>(colorIdx));
    };
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: Reverb Engine
    for (int i = 0; i < NVerDel::params::kRevModeCount; ++i)
    {
        auto& b = revModeBtns[static_cast<size_t>(i)];
        b.setButtonText(NVerDel::params::kRevModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "4ea8e8");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NVerDel::params::kRevMode, static_cast<float>(i));
        };
        addAndMakeVisible(b);
    }

    auto initKnob = [this](juce::Slider& s, const juce::String& accent, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        addAndMakeVisible(s);
    };

    initKnob(revDecaySlider,    "4ea8e8", 2.8);
    initKnob(revPreDelaySlider, "4ea8e8", 18.0);
    initKnob(revSizeSlider,     "4ea8e8", 100.0);
    initKnob(revModRateSlider,  "c78cff", 0.45);
    initKnob(revModDepthSlider, "c78cff", 28.0);
    initKnob(revDiffusionSlider,"4ea8e8", 75.0);
    initKnob(revHpfSlider,      "42c288", 80.0);
    initKnob(revLpfSlider,      "42c288", 12000.0);
    initKnob(revShimmerSlider,  "c78cff", 0.0);
    initKnob(revLevelSlider,    "4ea8e8", 75.0);

    revDecayAtt     = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevDecay, revDecaySlider);
    revPreDelayAtt  = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevPreDelay, revPreDelaySlider);
    revSizeAtt      = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevSize, revSizeSlider);
    revModRateAtt   = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevModRate, revModRateSlider);
    revModDepthAtt  = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevModDepth, revModDepthSlider);
    revDiffusionAtt = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevDiffusion, revDiffusionSlider);
    revHpfAtt       = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevHpf, revHpfSlider);
    revLpfAtt       = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevLpf, revLpfSlider);
    revShimmerAtt   = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevShimmer, revShimmerSlider);
    revLevelAtt     = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kRevLevel, revLevelSlider);

    for (int i = 0; i < static_cast<int>(NVerDel::params::kShimmerPitchNames.size()); ++i)
        revShimmerPitchBox.addItem(NVerDel::params::kShimmerPitchNames[static_cast<size_t>(i)], i + 1);
    revShimmerPitchAtt = std::make_unique<ComboAttachment>(apvts, NVerDel::params::kRevShimmerPitch, revShimmerPitchBox);
    addAndMakeVisible(revShimmerPitchBox);

    revPreSyncBtn.getProperties().set("accent", "4ea8e8");
    revPreSyncAtt = std::make_unique<ButtonAttachment>(apvts, NVerDel::params::kRevPreSync, revPreSyncBtn);
    addAndMakeVisible(revPreSyncBtn);

    for (int i = 0; i < static_cast<int>(nbundle::dsp::kSyncDivNames.size()); ++i)
        revPreSyncDivBox.addItem(nbundle::dsp::kSyncDivNames[static_cast<size_t>(i)], i + 1);
    revPreSyncDivAtt = std::make_unique<ComboAttachment>(apvts, NVerDel::params::kRevPreSyncDiv, revPreSyncDivBox);
    addAndMakeVisible(revPreSyncDivBox);

    // Card 2: Echo Engine
    for (int i = 0; i < NVerDel::params::kEchoModeCount; ++i)
    {
        auto& b = echoModeBtns[static_cast<size_t>(i)];
        b.setButtonText(NVerDel::params::kEchoModeShortNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NVerDel::params::kEchoMode, static_cast<float>(i));
        };
        addAndMakeVisible(b);
    }

    initKnob(echoDelaySlider,       "eab354", 375.0);
    initKnob(echoFeedbackSlider,    "eab354", 38.0);
    initKnob(echoSpreadSlider,      "42b8d4", 30.0);
    initKnob(echoOffsetSlider,      "42b8d4", 0.0, true);
    initKnob(echoDriveDetuneSlider, "e87b4a", 20.0);
    initKnob(echoHpfSlider,         "42c288", 20.0);
    initKnob(echoLpfSlider,         "42c288", 20000.0);
    initKnob(echoLevelSlider,       "eab354", 65.0);

    echoDelayAtt       = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kEchoDelay, echoDelaySlider);
    echoFeedbackAtt    = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kEchoFeedback, echoFeedbackSlider);
    echoSpreadAtt      = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kEchoSpread, echoSpreadSlider);
    echoOffsetAtt      = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kEchoOffset, echoOffsetSlider);
    echoDriveDetuneAtt = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kEchoDriveDetune, echoDriveDetuneSlider);
    echoHpfAtt         = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kEchoHpf, echoHpfSlider);
    echoLpfAtt         = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kEchoLpf, echoLpfSlider);
    echoLevelAtt       = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kEchoLevel, echoLevelSlider);

    echoTapBtn.getProperties().set("accent", "eab354");
    echoTapBtn.onClick = [this] { handleTapTempo(); };
    addAndMakeVisible(echoTapBtn);

    echoTimeModeBtn.getProperties().set("accent", "42b8d4");
    echoTimeModeBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NVerDel::params::kEchoTimeMode, 0);
        nbundle::dsp::setParamPlain(st, NVerDel::params::kEchoTimeMode, cur == 0 ? 1.0f : 0.0f);
        refreshControlStates();
    };
    addAndMakeVisible(echoTimeModeBtn);

    echoSyncBtn.getProperties().set("accent", "eab354");
    echoSyncAtt = std::make_unique<ButtonAttachment>(apvts, NVerDel::params::kEchoSync, echoSyncBtn);
    addAndMakeVisible(echoSyncBtn);

    for (int i = 0; i < static_cast<int>(nbundle::dsp::kSyncDivNames.size()); ++i)
        echoSyncDivBox.addItem(nbundle::dsp::kSyncDivNames[static_cast<size_t>(i)], i + 1);
    echoSyncDivAtt = std::make_unique<ComboAttachment>(apvts, NVerDel::params::kEchoSyncDiv, echoSyncDivBox);
    addAndMakeVisible(echoSyncDivBox);

    echoSyncDivRBox.addItem("LINK L", 1);
    for (int i = 0; i < static_cast<int>(nbundle::dsp::kSyncDivNames.size()); ++i)
        echoSyncDivRBox.addItem(nbundle::dsp::kSyncDivNames[static_cast<size_t>(i)], i + 2);
    echoSyncDivRAtt = std::make_unique<ComboAttachment>(apvts, NVerDel::params::kEchoSyncDivR, echoSyncDivRBox);
    addAndMakeVisible(echoSyncDivRBox);

    for (int i = 0; i < NVerDel::params::kEchoPitchCount; ++i)
        echoPitchBox.addItem(NVerDel::params::kEchoPitchNames[static_cast<size_t>(i)], i + 1);
    echoPitchAtt = std::make_unique<ComboAttachment>(apvts, NVerDel::params::kEchoPitch, echoPitchBox);
    addAndMakeVisible(echoPitchBox);

    for (int i = 0; i < NVerDel::params::kEchoPatternCount; ++i)
        echoPatternBox.addItem(NVerDel::params::kEchoPatternNames[static_cast<size_t>(i)], i + 1);
    echoPatternAtt = std::make_unique<ComboAttachment>(apvts, NVerDel::params::kEchoPattern, echoPatternBox);
    addAndMakeVisible(echoPatternBox);

    echoPingPongBtn.getProperties().set("accent", "42b8d4");
    echoPingPongAtt = std::make_unique<ButtonAttachment>(apvts, NVerDel::params::kEchoPingPong, echoPingPongBtn);
    addAndMakeVisible(echoPingPongBtn);

    echoFreezeBtn.getProperties().set("accent", "42b8d4");
    echoFreezeAtt = std::make_unique<ButtonAttachment>(apvts, NVerDel::params::kEchoFreeze, echoFreezeBtn);
    addAndMakeVisible(echoFreezeBtn);

    // Card 3: Color & Master
    for (int i = 0; i < NVerDel::params::kColorModeCount; ++i)
    {
        auto& b = colorModeBtns[static_cast<size_t>(i)];
        b.setButtonText(NVerDel::params::kColorModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "42c288");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NVerDel::params::kColorMode, static_cast<float>(i));
        };
        addAndMakeVisible(b);
    }

    for (int i = 0; i < 3; ++i)
    {
        auto& b = duckTargetBtns[static_cast<size_t>(i)];
        b.setButtonText(NVerDel::params::kDuckTargetNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "f0a038");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NVerDel::params::kDuckTarget, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    initKnob(widthSlider,       "42b8d4", 100.0);
    initKnob(duckSlider,        "f0a038", 15.0);
    initKnob(duckReleaseSlider, "f0a038", 140.0);
    initKnob(duckHpfSlider,     "f0a038", 20.0);
    initKnob(duckLpfSlider,     "f0a038", 20000.0);
    initKnob(crossSendSlider,   "eab354", 100.0);
    initKnob(mixSlider,         "eab354", 42.0);
    initKnob(outputSlider,      "eab354", 0.0, true);

    widthAtt       = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kWidth, widthSlider);
    duckAtt        = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kDuck, duckSlider);
    duckReleaseAtt = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kDuckRelease, duckReleaseSlider);
    duckHpfAtt     = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kDuckHpf, duckHpfSlider);
    duckLpfAtt     = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kDuckLpf, duckLpfSlider);
    crossSendAtt   = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kCrossSend, crossSendSlider);
    mixAtt         = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kMix, mixSlider);
    outputAtt      = std::make_unique<SliderAttachment>(apvts, NVerDel::params::kOutput, outputSlider);

    extScBtn.getProperties().set("accent", "f0a038");
    extScAtt = std::make_unique<ButtonAttachment>(apvts, NVerDel::params::kExtSc, extScBtn);
    addAndMakeVisible(extScBtn);

    // Preset Browser Overlay (added last!)
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nVerDel";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& p = NVerDel::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = p.name;
            e.category = p.category;
            e.isUser = false;
            e.factoryIndex = i;
            entries.push_back(std::move(e));
        }

        const auto userDir = getUserPresetDir();
        if (userDir.isDirectory())
        {
            for (const auto& f : userDir.findChildFiles(juce::File::findFiles, true, "*.xml"))
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                e.name = f.getFileNameWithoutExtension();
                e.category = nbundle::PresetBrowser::kUserCategory;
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
    adapter.loadPreset = [this](const nbundle::PresetEntry& e, juce::String& statusOut) -> bool
    {
        if (!e.isUser && e.factoryIndex >= 0)
        {
            processor.setCurrentProgram(e.factoryIndex);
            currentUserPresetPath.clear();
            statusOut = "Loaded " + e.name;
            return true;
        }
        if (e.isUser && e.file.existsAsFile() && processor.loadPresetFromFile(e.file))
        {
            currentUserPresetPath = e.file.getFullPathName();
            statusOut = "Loaded " + e.name;
            return true;
        }
        statusOut = "Failed to load preset";
        return false;
    };
    adapter.onSaveAs = [this] { savePresetDialog(); };
    adapter.onInit = [this]
    {
        processor.initPreset();
        currentUserPresetPath.clear();
        updatePresetDisplay();
        if (presetBrowser) presetBrowser->refresh();
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this]
    {
        updatePresetDisplay();
        refreshControlStates();
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    setSize(kBaseW, kBaseH);
    applyUiScale(nbundle::nearestScaleIndex(nbundle::loadSavedUiScale("nVerDel", 1.0f), kScales), false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NVerDelAudioProcessorEditor::~NVerDelAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NVerDelAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nVerDel")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

juce::String NVerDelAudioProcessorEditor::fmtSec(double sec)
{
    return juce::String(sec, sec >= 10.0 ? 1 : 2) + " s";
}

void NVerDelAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, static_cast<int>(kScales.size()) - 1);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(sc);
    setSize(kBaseW, kBaseH);
    if (persist)
        nbundle::saveUiScale("nVerDel", sc);
}

void NVerDelAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nVerDel Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NVerDelAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis](const juce::FileChooser& fc)
        {
            if (safeThis == nullptr)
                return;
            auto file = fc.getResult();
            if (file != juce::File())
            {
                if (!file.hasFileExtension(".xml"))
                    file = file.withFileExtension(".xml");
                if (safeThis->processor.savePresetToFile(file))
                {
                    safeThis->currentUserPresetPath = file.getFullPathName();
                    safeThis->updatePresetDisplay();
                    if (safeThis->presetBrowser) safeThis->presetBrowser->refresh();
                }
            }
        });
}

void NVerDelAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NVerDelAudioProcessorEditor::handleTapTempo()
{
    auto& st = processor.getState();
    if (nbundle::dsp::loadBool(st, NVerDel::params::kEchoSync, false))
        return;

    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    if (lastTapTimeMs > 0.0)
    {
        const double dt = nowMs - lastTapTimeMs;
        if (dt >= 40.0 && dt <= 2500.0)
        {
            const int idx = tapCount % static_cast<int>(tapIntervalsMs.size());
            tapIntervalsMs[static_cast<size_t>(idx)] = dt;
            ++tapCount;

            const int n = std::min(tapCount, static_cast<int>(tapIntervalsMs.size()));
            double sum = 0.0;
            for (int i = 0; i < n; ++i)
                sum += tapIntervalsMs[static_cast<size_t>(i)];
            const double avgMs = std::clamp(sum / static_cast<double>(n), 1.0, 2000.0);
            nbundle::dsp::setParamPlain(st, NVerDel::params::kEchoDelay, static_cast<float>(avgMs));
        }
        else if (dt > 2500.0)
        {
            tapCount = 0;
        }
    }
    lastTapTimeMs = nowMs;
}

void NVerDelAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const int routing = nbundle::dsp::loadInt(apvts, NVerDel::params::kRouting, 0);
    const int revMode = nbundle::dsp::loadInt(apvts, NVerDel::params::kRevMode, 3);
    const int echoMode = nbundle::dsp::loadInt(apvts, NVerDel::params::kEchoMode, 0);
    const int colorMode = nbundle::dsp::loadInt(apvts, NVerDel::params::kColorMode, 1);
    const int echoTimeMode = nbundle::dsp::loadInt(apvts, NVerDel::params::kEchoTimeMode, 0);
    const int duckTarget = nbundle::dsp::loadInt(apvts, NVerDel::params::kDuckTarget, 0);
    const bool syncOn = nbundle::dsp::loadBool(apvts, NVerDel::params::kEchoSync, false);
    const bool preSyncOn = nbundle::dsp::loadBool(apvts, NVerDel::params::kRevPreSync, false);
    const bool killDryOn = nbundle::dsp::loadBool(apvts, NVerDel::params::kKillDry, false);

    for (int i = 0; i < NVerDel::params::kRevModeCount; ++i)
        revModeBtns[static_cast<size_t>(i)].setToggleState(i == revMode, juce::dontSendNotification);

    for (int i = 0; i < NVerDel::params::kEchoModeCount; ++i)
        echoModeBtns[static_cast<size_t>(i)].setToggleState(i == echoMode, juce::dontSendNotification);

    for (int i = 0; i < NVerDel::params::kColorModeCount; ++i)
        colorModeBtns[static_cast<size_t>(i)].setToggleState(i == colorMode, juce::dontSendNotification);

    for (int i = 0; i < 3; ++i)
        duckTargetBtns[static_cast<size_t>(i)].setToggleState(i == duckTarget, juce::dontSendNotification);

    echoTimeModeBtn.setButtonText(echoTimeMode == 1 ? "FADE" : "GLIDE");
    echoTimeModeBtn.setToggleState(echoTimeMode == 1, juce::dontSendNotification);

    revPreDelaySlider.setEnabled(!preSyncOn);
    revPreSyncDivBox.setEnabled(preSyncOn);
    echoDelaySlider.setEnabled(!syncOn);
    echoTapBtn.setEnabled(!syncOn);
    echoSyncDivBox.setEnabled(syncOn);
    echoSyncDivRBox.setEnabled(syncOn);
    crossSendSlider.setEnabled(routing != 2);
    mixSlider.setEnabled(!killDryOn);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NVerDelAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          currentMeters.duckGrDb, true);
    refreshControlStates();

    // Only repaint bottom readout cards when a displayed parameter value or mode actually changes
    uint64_t hash = 14695981039346656037ULL;
    auto mixVal = [&](double v) {
        const auto bits = static_cast<uint64_t>(std::llround(v * 1000.0));
        hash ^= bits;
        hash *= 1099511628211ULL;
    };
    mixVal(revDecaySlider.getValue());
    mixVal(revPreDelaySlider.getValue());
    mixVal(revPreSyncBtn.getToggleState() ? 1.0 : 0.0);
    mixVal(revPreSyncDivBox.getSelectedItemIndex());
    mixVal(revSizeSlider.getValue());
    mixVal(revModRateSlider.getValue());
    mixVal(revModDepthSlider.getValue());
    mixVal(revDiffusionSlider.getValue());
    mixVal(revHpfSlider.getValue());
    mixVal(revLpfSlider.getValue());
    mixVal(revShimmerSlider.getValue());
    mixVal(revLevelSlider.getValue());
    mixVal(echoDelaySlider.getValue());
    mixVal(echoSyncBtn.getToggleState() ? 1.0 : 0.0);
    mixVal(echoSyncDivBox.getSelectedItemIndex());
    mixVal(echoSyncDivRBox.getSelectedItemIndex());
    mixVal(nbundle::dsp::loadInt(processor.getState(), NVerDel::params::kEchoMode, 0));
    mixVal(echoFeedbackSlider.getValue());
    mixVal(echoSpreadSlider.getValue());
    mixVal(echoOffsetSlider.getValue());
    mixVal(echoDriveDetuneSlider.getValue());
    mixVal(echoHpfSlider.getValue());
    mixVal(echoLpfSlider.getValue());
    mixVal(echoLevelSlider.getValue());
    mixVal(widthSlider.getValue());
    mixVal(duckSlider.getValue());
    mixVal(duckReleaseSlider.getValue());
    mixVal(duckHpfSlider.getValue());
    mixVal(duckLpfSlider.getValue());
    mixVal(crossSendSlider.getValue());
    mixVal(mixSlider.getValue());
    mixVal(outputSlider.getValue());
    mixVal(killDryBtn.getToggleState() ? 1.0 : 0.0);

    if (hash != lastReadoutHash)
    {
        lastReadoutHash = hash;
        repaint(0, 264, kBaseW, kBaseH - 264);
    }
}

void NVerDelAudioProcessorEditor::resized()
{
    // Top bar (y=0..48)
    powerBtn.setBounds(142, 11, 28, 26);
    prevPresetBtn.setBounds(180, 11, 26, 26);
    presetDisplay.setBounds(208, 10, 266, 28);
    nextPresetBtn.setBounds(476, 11, 26, 26);
    savePresetBtn.setBounds(508, 11, 48, 26);

    slotABtn.setBounds(570, 11, 26, 26);
    copyABBtn.setBounds(598, 11, 22, 26);
    slotBBtn.setBounds(622, 11, 26, 26);
    undoBtn.setBounds(660, 11, 46, 26);
    redoBtn.setBounds(708, 11, 46, 26);

    freezeBtn.setBounds(768, 11, 64, 26);
    mixLockBtn.setBounds(838, 11, 76, 26);
    killDryBtn.setBounds(920, 11, 72, 26);
    clearBtn.setBounds(998, 11, 58, 26);
    scaleBtn.setBounds(1076, 11, 52, 26);

    // Upper Deck (y=56..256)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 1030, 200);
    meterBridge.setBounds(1050, 56, 78, 200);

    // Card 1: Reverb Engine (x=12..432, y=266..588)
    revShimmerPitchBox.setBounds(184, 270, 76, 20);
    revPreSyncBtn.setBounds(268, 270, 74, 20);
    revPreSyncDivBox.setBounds(346, 270, 76, 20);

    for (int i = 0; i < NVerDel::params::kRevModeCount; ++i)
    {
        const int col = i % 4;
        const int row = i / 4;
        revModeBtns[static_cast<size_t>(i)].setBounds(24 + col * 100, 296 + row * 28, 94, 24);
    }

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size = 48)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    const int revCx1[5] = { 62, 142, 222, 302, 382 };
    placeKnob(revDecaySlider,    revCx1[0], 374, 46);
    placeKnob(revPreDelaySlider, revCx1[1], 374, 46);
    placeKnob(revSizeSlider,     revCx1[2], 374, 46);
    placeKnob(revModRateSlider,  revCx1[3], 374, 46);
    placeKnob(revShimmerSlider,  revCx1[4], 374, 46);

    const int revCx2[5] = { 62, 142, 222, 302, 382 };
    placeKnob(revModDepthSlider,  revCx2[0], 486, 46);
    placeKnob(revDiffusionSlider, revCx2[1], 486, 46);
    placeKnob(revHpfSlider,       revCx2[2], 486, 46);
    placeKnob(revLpfSlider,       revCx2[3], 486, 46);
    placeKnob(revLevelSlider,     revCx2[4], 486, 46);

    // Card 2: Echo Engine (x=442..872, y=266..588)
    echoPitchBox.setBounds(590, 270, 82, 20);
    echoTapBtn.setBounds(676, 270, 42, 20);
    echoTimeModeBtn.setBounds(722, 270, 54, 20);
    echoFreezeBtn.setBounds(780, 270, 80, 20);

    for (int i = 0; i < NVerDel::params::kEchoModeCount; ++i)
    {
        const int col = i % 4;
        const int row = i / 4;
        echoModeBtns[static_cast<size_t>(i)].setBounds(454 + col * 103, 296 + row * 25, 97, 21);
    }

    const int echoCx[4] = { 496, 602, 708, 814 };
    placeKnob(echoDelaySlider,       echoCx[0], 388, 42);
    placeKnob(echoFeedbackSlider,    echoCx[1], 388, 42);
    placeKnob(echoSpreadSlider,      echoCx[2], 388, 42);
    placeKnob(echoOffsetSlider,      echoCx[3], 388, 42);

    placeKnob(echoDriveDetuneSlider, echoCx[0], 466, 42);
    placeKnob(echoHpfSlider,         echoCx[1], 466, 42);
    placeKnob(echoLpfSlider,         echoCx[2], 466, 42);
    placeKnob(echoLevelSlider,       echoCx[3], 466, 42);

    echoSyncBtn.setBounds(454, 546, 50, 24);
    echoSyncDivBox.setBounds(508, 546, 72, 24);
    echoSyncDivRBox.setBounds(584, 546, 74, 24);
    echoPatternBox.setBounds(664, 546, 104, 24);
    echoPingPongBtn.setBounds(774, 546, 86, 24);

    // Card 3: Color & Master (x=882..1128, y=266..588)
    extScBtn.setBounds(1054, 270, 64, 20);
    for (int i = 0; i < NVerDel::params::kColorModeCount; ++i)
    {
        const int col = i % 2;
        const int row = i / 2;
        colorModeBtns[static_cast<size_t>(i)].setBounds(894 + col * 114, 296 + row * 24, 108, 21);
    }

    const int masterCx[4] = { 916, 976, 1036, 1096 };
    placeKnob(widthSlider,       masterCx[0], 368, 38);
    placeKnob(duckSlider,        masterCx[1], 368, 38);
    placeKnob(duckReleaseSlider, masterCx[2], 368, 38);
    placeKnob(crossSendSlider,   masterCx[3], 368, 38);

    placeKnob(duckHpfSlider,     masterCx[0], 456, 38);
    placeKnob(duckLpfSlider,     masterCx[1], 456, 38);
    placeKnob(mixSlider,         masterCx[2], 456, 38);
    placeKnob(outputSlider,      masterCx[3], 456, 38);

    for (int i = 0; i < 3; ++i)
        duckTargetBtns[static_cast<size_t>(i)].setBounds(894 + i * 76, 546, 72, 24);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NVerDelAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 12, 4, 124, 40 }, "nVerDel", "REVERB + ECHO");

    // Cards
    nbundle::drawCard(g, { 12,  266, 420, 322 }, "REVERB ENGINE",  kSky);
    nbundle::drawCard(g, { 442, 266, 430, 322 }, "ECHO ENGINE",    kGold);
    nbundle::drawCard(g, { 882, 266, 246, 322 }, "COLOR & MASTER", kEmerald);

    const bool preSyncOn = revPreSyncBtn.getToggleState();
    const juce::String preDelayText = preSyncOn
        ? nbundle::dsp::kSyncDivNames[static_cast<size_t>(std::clamp(revPreSyncDivBox.getSelectedItemIndex(), 0, 11))]
        : nbundle::fmtMs(revPreDelaySlider.getValue());

    // Knob readouts
    nbundle::drawKnobReadout(g, revDecaySlider,     "DECAY",     fmtSec(revDecaySlider.getValue()));
    nbundle::drawKnobReadout(g, revPreDelaySlider,  "PRE-DELAY", preDelayText);
    nbundle::drawKnobReadout(g, revSizeSlider,      "SIZE",      nbundle::fmtPct(revSizeSlider.getValue()));
    nbundle::drawKnobReadout(g, revModRateSlider,   "MOD RATE",  juce::String(revModRateSlider.getValue(), 2) + " Hz");
    nbundle::drawKnobReadout(g, revShimmerSlider,   "SHIMMER",   nbundle::fmtPct(revShimmerSlider.getValue()));
    nbundle::drawKnobReadout(g, revModDepthSlider,  "MOD DEPTH", nbundle::fmtPct(revModDepthSlider.getValue()));
    nbundle::drawKnobReadout(g, revDiffusionSlider, "DIFFUSION", nbundle::fmtPct(revDiffusionSlider.getValue()));
    nbundle::drawKnobReadout(g, revHpfSlider,       "HPF",       nbundle::fmtFreq(revHpfSlider.getValue()));
    nbundle::drawKnobReadout(g, revLpfSlider,       "LPF",       nbundle::fmtFreq(revLpfSlider.getValue()));
    nbundle::drawKnobReadout(g, revLevelSlider,     "REV LEVEL", nbundle::fmtPct(revLevelSlider.getValue()));

    const bool syncOn = echoSyncBtn.getToggleState();
    const int syncIdxL = std::clamp(echoSyncDivBox.getSelectedItemIndex(), 0, 11);
    const int syncIdxR = echoSyncDivRBox.getSelectedItemIndex();
    const juce::String delayText = syncOn
        ? (syncIdxR > 0
            ? juce::String(nbundle::dsp::kSyncDivNames[static_cast<size_t>(syncIdxL)]) + "|"
              + juce::String(nbundle::dsp::kSyncDivNames[static_cast<size_t>(std::clamp(syncIdxR - 1, 0, 11))])
            : juce::String(nbundle::dsp::kSyncDivNames[static_cast<size_t>(syncIdxL)]))
        : nbundle::fmtMs(echoDelaySlider.getValue());

    const int echoMode = nbundle::dsp::loadInt(processor.getState(), NVerDel::params::kEchoMode, 0);
    const juce::String driveLabel = (echoMode >= 5 && echoMode <= 10) ? "DETUNE" : "DRIVE";

    nbundle::drawKnobReadout(g, echoDelaySlider,       "DELAY",    delayText);
    nbundle::drawKnobReadout(g, echoFeedbackSlider,    "FEEDBACK", nbundle::fmtPct(echoFeedbackSlider.getValue()));
    nbundle::drawKnobReadout(g, echoSpreadSlider,      "SPREAD",   nbundle::fmtPct(echoSpreadSlider.getValue()));
    nbundle::drawKnobReadout(g, echoOffsetSlider,      "L/R OFF",  nbundle::fmtPct(echoOffsetSlider.getValue()));
    nbundle::drawKnobReadout(g, echoDriveDetuneSlider, driveLabel, nbundle::fmtPct(echoDriveDetuneSlider.getValue()));
    nbundle::drawKnobReadout(g, echoHpfSlider,         "HPF",      echoHpfSlider.getValue() <= 20.5 ? "OFF" : nbundle::fmtFreq(echoHpfSlider.getValue()));
    nbundle::drawKnobReadout(g, echoLpfSlider,         "LPF",      echoLpfSlider.getValue() >= 19950.0 ? "OFF" : nbundle::fmtFreq(echoLpfSlider.getValue()));
    nbundle::drawKnobReadout(g, echoLevelSlider,       "ECHO LVL", nbundle::fmtPct(echoLevelSlider.getValue()));

    nbundle::drawKnobReadout(g, widthSlider,       "WIDTH",    nbundle::fmtPct(widthSlider.getValue()));
    nbundle::drawKnobReadout(g, duckSlider,        "DUCK",     nbundle::fmtPct(duckSlider.getValue()));
    nbundle::drawKnobReadout(g, duckReleaseSlider, "DUCK REL", nbundle::fmtMs(duckReleaseSlider.getValue()));
    nbundle::drawKnobReadout(g, crossSendSlider,   "X-SEND",   nbundle::fmtPct(crossSendSlider.getValue()));
    nbundle::drawKnobReadout(g, duckHpfSlider,     "DUCK HP",  duckHpfSlider.getValue() <= 20.5 ? "OFF" : nbundle::fmtFreq(duckHpfSlider.getValue()));
    nbundle::drawKnobReadout(g, duckLpfSlider,     "DUCK LP",  duckLpfSlider.getValue() >= 19950.0 ? "OFF" : nbundle::fmtFreq(duckLpfSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,         "MIX",      nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider,      "OUTPUT",   nbundle::fmtDb(outputSlider.getValue()));

    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("PITCH", 548, 270, 38, 20, juce::Justification::centredRight);

    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("DUCK TARGET", 894, 531, 224, 13, juce::Justification::centred);
}

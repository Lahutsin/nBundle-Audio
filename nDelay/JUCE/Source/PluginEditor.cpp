#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1080;
constexpr int kBaseHeight = 560;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

juce::String fmtHzRate(double hz)
{
    return juce::String(hz, hz < 1.0 ? 2 : 1) + " Hz";
}

juce::String fmtOffsetPct(double pct)
{
    if (std::abs(pct) < 0.05)
        return "0.0%";
    const juce::String prefix = (pct > 0.0) ? "+" : "";
    return prefix + juce::String(pct, 1) + "%";
}
} // namespace

// ============================================================================
// Recessed OLED Delay Tap, Filter Response & Ducking Visualizer
// ============================================================================
DelayOledDisplay::DelayOledDisplay(NDelayAudioProcessor& proc)
    : processor(proc)
{
    juce::ignoreUnused(processor);
}

void DelayOledDisplay::updateData(const NDelay::MeterSnapshot& meters)
{
    snap = meters;
    animPhase += 0.09f;
    if (animPhase > juce::MathConstants<float>::twoPi)
        animPhase -= juce::MathConstants<float>::twoPi;

    smoothDuckGr = smoothDuckGr * 0.72f + snap.duckGrDb * 0.28f;
    smoothWetL   = smoothWetL   * 0.65f + snap.wetLevelL * 0.35f;
    smoothWetR   = smoothWetR   * 0.65f + snap.wetLevelR * 0.35f;
    repaint();
}

void DelayOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED well
    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.18f), bounds.getX(), bounds.getY(),
                                           kSurfaceWell.brighter(0.05f), bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle(bounds, 8.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 8.0f, 1.0f);

    // Inner subtle top shadow
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.drawHorizontalLine(juce::roundToInt(bounds.getY() + 1.5f), bounds.getX() + 6.0f, bounds.getRight() - 6.0f);

    // Header strip inside OLED
    const auto headerArea = bounds.reduced(14.0f, 8.0f).removeFromTop(18.0f);
    const int modeIdx = juce::jlimit(0, NDelay::params::kModeCount - 1, snap.mode);
    const juce::String modeStr = NDelay::params::kModeNames[static_cast<size_t>(modeIdx)];

    const juce::String sep = juce::String::fromUTF8("   \xE2\x80\xA2   ");
    juce::String modeLabel = modeStr;
    if (snap.pingPongActive && modeIdx != NDelay::params::kModePingPong)
        modeLabel += " + PP";
    if (snap.msModeActive)
        modeLabel += " [M/S]";
    juce::String statusText = modeLabel + sep
                            + (snap.msModeActive ? "M: " : "L: ") + nbundle::fmtMs(snap.effectiveTimeLMs)
                            + (snap.msModeActive ? "   S: " : "   R: ") + nbundle::fmtMs(snap.effectiveTimeRMs)
                            + sep + "FB: " + nbundle::fmtPct(snap.feedbackPct);
    const int patIdx = juce::jlimit(0, NDelay::params::kTapPatternCount - 1, snap.tapPattern);
    if (patIdx != NDelay::params::kTapPatternSingle)
        statusText += sep + juce::String(NDelay::params::kTapPatternNames[static_cast<size_t>(patIdx)]);
    const int pitchIdx = juce::jlimit(0, NDelay::params::kPitchFbCount - 1, snap.pitchFb);
    if (pitchIdx != NDelay::params::kPitchFbOff)
        statusText += sep + "PITCH " + juce::String(NDelay::params::kPitchFbNames[static_cast<size_t>(pitchIdx)]);
    if (snap.diffusionPct >= 0.5f)
        statusText += sep + "DIFF: " + nbundle::fmtPct(snap.diffusionPct);
    if (std::abs(snap.offsetPct) >= 0.1f)
        statusText += sep + "SWING: " + fmtOffsetPct(snap.offsetPct);
    if (snap.timeMode == NDelay::params::kTimeModeFade)
        statusText += sep + "FADE";
    if (snap.syncActive)
        statusText += sep + juce::String(static_cast<int>(std::round(snap.bpm))) + " BPM";
    if (snap.killDryActive)
        statusText += sep + "KILL DRY";
    if (snap.freezeActive)
        statusText += sep + "FROZEN";

    g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    g.setColour(snap.freezeActive ? kCyan : kGold);
    g.drawFittedText(statusText, headerArea.withTrimmedRight(235.0f).toNearestInt(),
                     juce::Justification::centredLeft, 1, 0.85f);

    // Feedback Filter Response Mini-Graph (right side of OLED)
    const auto filterBox = juce::Rectangle<float>(bounds.getRight() - 224.0f, bounds.getY() + 10.0f, 210.0f, 114.0f);
    {
        g.setColour(juce::Colour(0xff10141c));
        g.fillRoundedRectangle(filterBox, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(filterBox, 5.0f, 0.9f);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("FEEDBACK FILTER", filterBox.getX() + 8.0f, filterBox.getY() + 4.0f, 110.0f, 12.0f, juce::Justification::left);

        g.setColour(kGold.withAlpha(0.9f));
        g.drawText(nbundle::fmtFreq(snap.hpfHz) + " - " + nbundle::fmtFreq(snap.lpfHz),
                   filterBox.getRight() - 102.0f, filterBox.getY() + 4.0f, 94.0f, 12.0f, juce::Justification::right);

        const auto fPlot = filterBox.reduced(8.0f, 6.0f).withTrimmedTop(14.0f).withTrimmedBottom(12.0f);

        // Subtle grid
        g.setColour(juce::Colour(0xff1c2230));
        g.drawHorizontalLine(juce::roundToInt(fPlot.getY() + fPlot.getHeight() * 0.25f), fPlot.getX(), fPlot.getRight());
        g.drawHorizontalLine(juce::roundToInt(fPlot.getY() + fPlot.getHeight() * 0.65f), fPlot.getX(), fPlot.getRight());

        nbundle::dsp::Biquad64 hpBq, lpBq, modeBq;
        constexpr double visSr = 48000.0;
        if (snap.hpfHz > 20.5f) hpBq.setHighpass(visSr, snap.hpfHz, 0.7071);
        if (snap.lpfHz < 19950.0f) lpBq.setLowpass(visSr, snap.lpfHz, 0.7071);
        if (snap.mode == NDelay::params::kModeTape)      modeBq.setLowpass(visSr, 10200.0, 0.82);
        else if (snap.mode == NDelay::params::kModeBbd)  modeBq.setLowpass(visSr, 4800.0, 0.95);

        juce::Path respPath;
        juce::Path fillPath;
        constexpr int pts = 64;
        const double logMin = std::log10(20.0);
        const double logMax = std::log10(20000.0);

        for (int i = 0; i <= pts; ++i)
        {
            const double norm = static_cast<double>(i) / static_cast<double>(pts);
            const double freq = std::pow(10.0, logMin + norm * (logMax - logMin));
            const double mag  = hpBq.magnitudeAt(freq, visSr)
                              * lpBq.magnitudeAt(freq, visSr)
                              * modeBq.magnitudeAt(freq, visSr);
            const double db   = juce::jlimit(-24.0, 4.0, 20.0 * std::log10(std::max(1.0e-5, mag)));
            const float x     = fPlot.getX() + static_cast<float>(norm) * fPlot.getWidth();
            const float yNorm = static_cast<float>((4.0 - db) / 28.0);
            const float y     = fPlot.getY() + yNorm * fPlot.getHeight();

            if (i == 0)
            {
                respPath.startNewSubPath(x, y);
                fillPath.startNewSubPath(x, fPlot.getBottom());
                fillPath.lineTo(x, y);
            }
            else
            {
                respPath.lineTo(x, y);
                fillPath.lineTo(x, y);
            }
        }
        fillPath.lineTo(fPlot.getRight(), fPlot.getBottom());
        fillPath.closeSubPath();

        g.setColour(kGold.withAlpha(0.16f));
        g.fillPath(fillPath);
        g.setColour(kGold.withAlpha(0.92f));
        g.strokePath(respPath, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setFont(juce::Font(juce::FontOptions(7.5f)));
        g.setColour(kTextDim);
        g.drawText("20",  juce::roundToInt(fPlot.getX()), juce::roundToInt(fPlot.getBottom() + 1.0f), 20, 10, juce::Justification::left);
        g.drawText("1k",  juce::roundToInt(fPlot.getCentreX() - 12.0f), juce::roundToInt(fPlot.getBottom() + 1.0f), 24, 10, juce::Justification::centred);
        g.drawText("20k", juce::roundToInt(fPlot.getRight() - 24.0f), juce::roundToInt(fPlot.getBottom() + 1.0f), 24, 10, juce::Justification::right);
    }

    // Live Ducking Bar Panel (below filter box on right side of OLED)
    const auto duckBox = juce::Rectangle<float>(bounds.getRight() - 224.0f, filterBox.getBottom() + 8.0f, 210.0f, 52.0f);
    {
        g.setColour(juce::Colour(0xff10141c));
        g.fillRoundedRectangle(duckBox, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(duckBox, 5.0f, 0.9f);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText(snap.extScActive ? "DUCKING GR (EXT)" : "DUCKING GR",
                   duckBox.getX() + 8.0f, duckBox.getY() + 6.0f, 118.0f, 12.0f, juce::Justification::left);

        g.setColour(smoothDuckGr > 0.2f ? kAmber : kTextMuted);
        g.drawText("-" + juce::String(smoothDuckGr, 1) + " dB",
                   duckBox.getRight() - 68.0f, duckBox.getY() + 6.0f, 60.0f, 12.0f, juce::Justification::right);

        const auto barBg = juce::Rectangle<float>(duckBox.getX() + 8.0f, duckBox.getY() + 24.0f, duckBox.getWidth() - 16.0f, 14.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(barBg, 3.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(barBg, 3.0f, 0.7f);

        const float normGr = juce::jlimit(0.0f, 1.0f, smoothDuckGr / 24.0f);
        if (normGr > 0.005f)
        {
            auto fill = barBg.reduced(1.5f);
            fill.setWidth(fill.getWidth() * normGr);
            juce::ColourGradient grad(kGold, fill.getX(), fill.getY(), kCoral, fill.getRight(), fill.getY(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(fill, 2.0f);
        }
    }

    // Main Plot Area for L/R echo taps & decay envelope (left ~720px of OLED)
    const auto plot = juce::Rectangle<float>(bounds.getX() + 14.0f, bounds.getY() + 34.0f,
                                             bounds.getWidth() - 252.0f, bounds.getHeight() - 56.0f);
    const float midY  = plot.getCentreY();
    const float halfH = plot.getHeight() * 0.44f;

    const float maxTap   = std::max(snap.effectiveTimeLMs, snap.effectiveTimeRMs);
    const float windowMs = (maxTap > 900.0f) ? 4000.0f : 2000.0f;

    // Vertical time grid lines
    constexpr int numGrid = 8;
    for (int i = 0; i <= numGrid; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(numGrid);
        const float gx   = plot.getX() + norm * plot.getWidth();
        g.setColour(juce::Colour(0xff1b212d).withAlpha(i % 2 == 0 ? 0.85f : 0.45f));
        g.drawVerticalLine(juce::roundToInt(gx), plot.getY(), plot.getBottom());

        if (i % 2 == 0)
        {
            const float tMs = norm * windowMs;
            const juce::String lbl = (tMs < 1.0f) ? "0 ms"
                                   : (tMs >= 1000.0f ? juce::String(tMs * 0.001f, 1) + " s"
                                                     : juce::String(static_cast<int>(tMs)) + " ms");
            g.setFont(juce::Font(juce::FontOptions(8.5f)));
            g.setColour(kTextDim);
            g.drawText(lbl, juce::roundToInt(gx) - 18, juce::roundToInt(plot.getBottom() + 3.0f),
                       38, 12, juce::Justification::centred);
        }
    }

    // Center axis line (divides L upper amber vs R lower sky-blue)
    g.setColour(kBorderLight.withAlpha(0.65f));
    g.drawHorizontalLine(juce::roundToInt(midY), plot.getX(), plot.getRight());

    // Channel badges on left
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kAmber.withAlpha(0.85f));
    g.drawText(snap.msModeActive ? "M" : "L", juce::roundToInt(plot.getX() + 4.0f), juce::roundToInt(plot.getY() + 2.0f), 14, 12, juce::Justification::left);
    g.setColour(kSky.withAlpha(0.85f));
    g.drawText(snap.msModeActive ? "S" : "R", juce::roundToInt(plot.getX() + 4.0f), juce::roundToInt(plot.getBottom() - 14.0f), 14, 12, juce::Justification::left);

    // Dry impulse stem at t = 0
    {
        const float x0 = plot.getX() + 1.5f;
        const float dryH = halfH * 0.85f;
        g.setColour(kTextMain.withAlpha(0.45f));
        g.drawLine(x0, midY - dryH, x0, midY + dryH, 2.0f);
    }

    // Compute and draw L/R tap trains & decay envelopes
    const float tL = std::max(5.0f, snap.effectiveTimeLMs);
    const float tR = std::max(5.0f, snap.effectiveTimeRMs);
    const float fb = snap.freezeActive ? 0.98f : juce::jlimit(0.0f, 0.96f, snap.feedbackPct * 0.01f);
    const float wetBoostL = 0.72f + 0.28f * std::min(1.0f, smoothWetL * 2.5f);
    const float wetBoostR = 0.72f + 0.28f * std::min(1.0f, smoothWetR * 2.5f);
    const bool isPingPong = snap.pingPongActive;

    juce::Path envL, envR;
    bool envLStarted = false, envRStarted = false;

    auto drawTap = [&](float timeMs, float amp, bool isLeft)
    {
        if (timeMs > windowMs || amp < 0.015f)
            return;

        const float x    = plot.getX() + (timeMs / windowMs) * plot.getWidth();
        const float h    = amp * halfH * (isLeft ? wetBoostL : wetBoostR);
        const float yTip = isLeft ? (midY - h) : (midY + h);
        const juce::Colour col = snap.freezeActive ? kCyan : (isLeft ? kAmber : kSky);

        // Glow halo
        g.setColour(col.withAlpha(0.18f * amp));
        g.drawLine(x, midY, x, yTip, 6.0f);

        // Crisp tap stem
        g.setColour(col.withAlpha(0.45f + 0.55f * amp));
        g.drawLine(x, midY, x, yTip, 2.0f);

        // Tip dot
        g.setColour(col.brighter(0.25f).withAlpha(0.65f + 0.35f * amp));
        g.fillEllipse(x - 2.6f, yTip - 2.6f, 5.2f, 5.2f);

        if (isLeft)
        {
            if (!envLStarted) { envL.startNewSubPath(x, yTip); envLStarted = true; }
            else envL.lineTo(x, yTip);
        }
        else
        {
            if (!envRStarted) { envR.startNewSubPath(x, yTip); envRStarted = true; }
            else envR.lineTo(x, yTip);
        }
    };

    const int tapPatIdx = juce::jlimit(0, NDelay::params::kTapPatternCount - 1, snap.tapPattern);
    if (tapPatIdx != NDelay::params::kTapPatternSingle)
    {
        const auto& spec = NDelay::params::getTapPatternSpec(tapPatIdx);
        float amp = 1.0f;
        for (int n = 0; n < 16 && amp >= 0.02f; ++n)
        {
            const float baseL = static_cast<float>(n) * tL;
            const float baseR = static_cast<float>(n) * tR;
            if (baseL > windowMs && baseR > windowMs)
                break;

            for (int k = 0; k < spec.count; ++k)
            {
                const auto& td = spec.taps[static_cast<size_t>(k)];
                const float tapAmp = amp * td.gain;
                if (snap.msModeActive)
                {
                    drawTap(baseL + td.ratio * tL, tapAmp, true);
                    drawTap(baseR + td.ratio * tR, tapAmp, false);
                }
                else
                {
                    const float panAngle = (td.pan + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
                    const float tapT = baseL + td.ratio * tL;
                    drawTap(tapT, tapAmp * std::cos(panAngle), true);
                    drawTap(tapT, tapAmp * std::sin(panAngle), false);
                }
            }
            amp *= (fb > 0.001f ? fb : 0.0f);
        }
    }
    else if (isPingPong)
    {
        float t = tL;
        float amp = 1.0f;
        bool leftTurn = true;
        for (int n = 0; n < 32 && t <= windowMs && amp >= 0.015f; ++n)
        {
            drawTap(t, amp, leftTurn);
            amp *= (fb > 0.001f ? fb : 0.0f);
            leftTurn = !leftTurn;
            t += leftTurn ? tL : tR;
        }
    }
    else
    {
        float ampL = 1.0f;
        for (int n = 1; n <= 32; ++n)
        {
            const float t = tL * static_cast<float>(n);
            if (t > windowMs || ampL < 0.015f) break;
            drawTap(t, ampL, true);
            ampL *= fb;
        }

        float ampR = 1.0f;
        for (int n = 1; n <= 32; ++n)
        {
            const float t = tR * static_cast<float>(n);
            if (t > windowMs || ampR < 0.015f) break;
            drawTap(t, ampR, false);
            ampR *= fb;
        }
    }

    // Decay envelope curves
    if (envLStarted)
    {
        g.setColour((snap.freezeActive ? kCyan : kAmber).withAlpha(0.38f));
        g.strokePath(envL, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    if (envRStarted)
    {
        g.setColour((snap.freezeActive ? kCyan : kSky).withAlpha(0.38f));
        g.strokePath(envR, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Self-oscillation warning badge when FB > 100%
    if (snap.feedbackPct > 100.0f && !snap.freezeActive)
    {
        const auto warnArea = juce::Rectangle<float>(plot.getRight() - 108.0f, plot.getY() + 4.0f, 102.0f, 16.0f);
        g.setColour(kCoral.withAlpha(0.22f));
        g.fillRoundedRectangle(warnArea, 3.5f);
        g.setColour(kCoral);
        g.drawRoundedRectangle(warnArea, 3.5f, 0.9f);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.drawText("SELF-OSC LIMIT", warnArea, juce::Justification::centred);
    }
}

// ============================================================================
// Main Plugin Editor (1080 x 560)
// ============================================================================
NDelayAudioProcessorEditor::NDelayAudioProcessorEditor(NDelayAudioProcessor& p)
    : AudioProcessorEditor(&p)
    , processor(p)
{
    setLookAndFeel(&lookAndFeel);

    auto& state = processor.getState();

    // Header buttons
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("solidOn", true);
    powerBtn.getProperties().set("accent", "eab354");
    addAndMakeVisible(powerBtn);
    powerAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::power, powerBtn);

    addAndMakeVisible(prevPresetBtn);
    addAndMakeVisible(presetDisplay);
    addAndMakeVisible(nextPresetBtn);
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("solidOn", true);
    slotBBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    freezeBtn.getProperties().set("accent", "42b8d4");
    freezeBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(freezeBtn);
    freezeAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::freeze, freezeBtn);

    addAndMakeVisible(scaleBtn);

    prevPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    nextPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(1); };
    presetDisplay.onClick = [this]
    {
        if (!presetBrowser) return;
        if (presetBrowser->isOpen()) presetBrowser->close();
        else presetBrowser->open();
    };
    savePresetBtn.onClick = [this] { savePresetDialog(); };

    slotABtn.onClick  = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick  = [this] { processor.selectSlot(true);  refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    undoBtn.onClick   = [this] { processor.getUndoManager().undo(); };
    redoBtn.onClick   = [this] { processor.getUndoManager().redo(); };
    scaleBtn.onClick  = [this] { applyUiScale((scaleIndex + 1) % 4, true); };

    // Upper OLED & shared MeterBridge
    oledDisplay = std::make_unique<DelayOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: MODE & TIME buttons
    for (int i = 0; i < NDelay::params::kModeCount; ++i)
    {
        auto& b = modeBtns[static_cast<size_t>(i)];
        b.setButtonText(NDelay::params::kModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NDelay::params::mode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    syncBtn.getProperties().set("accent", "4ea8e8");
    linkBtn.getProperties().set("accent", "eab354");
    pingPongBtn.getProperties().set("accent", "42b8d4");
    tapBtn.getProperties().set("accent", "f0a038");
    timeModeBtn.getProperties().set("accent", "42b8d4");
    tapPatternBtn.getProperties().set("accent", "eab354");
    addAndMakeVisible(syncBtn);
    addAndMakeVisible(linkBtn);
    addAndMakeVisible(pingPongBtn);
    addAndMakeVisible(tapBtn);
    addAndMakeVisible(timeModeBtn);
    addAndMakeVisible(tapPatternBtn);
    syncAtt     = std::make_unique<ButtonAttachment>(state, NDelay::params::sync, syncBtn);
    linkAtt     = std::make_unique<ButtonAttachment>(state, NDelay::params::link, linkBtn);
    pingPongAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::pingPong, pingPongBtn);

    tapBtn.onClick = [this] { handleTapTempo(); };
    timeModeBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::timeMode, NDelay::params::kTimeModeRepitch);
        const int next = (cur == NDelay::params::kTimeModeRepitch)
                       ? NDelay::params::kTimeModeFade
                       : NDelay::params::kTimeModeRepitch;
        nbundle::dsp::setParamPlain(st, NDelay::params::timeMode, static_cast<float>(next));
        refreshControlStates();
    };
    tapPatternBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::tapPattern, NDelay::params::kTapPatternSingle);
        const int next = (cur + 1) % NDelay::params::kTapPatternCount;
        nbundle::dsp::setParamPlain(st, NDelay::params::tapPattern, static_cast<float>(next));
        refreshControlStates();
    };

    pitchFbBtn.getProperties().set("accent", "c78cff");
    addAndMakeVisible(pitchFbBtn);
    pitchFbBtn.onClick = [this]
    {
        auto& st = processor.getState();
        const int cur = nbundle::dsp::loadInt(st, NDelay::params::pitchFb, NDelay::params::kPitchFbOff);
        const int next = (cur + 1) % NDelay::params::kPitchFbCount;
        nbundle::dsp::setParamPlain(st, NDelay::params::pitchFb, static_cast<float>(next));
        refreshControlStates();
    };

    // Configure rotaries via shared NBundleLookAndFeel helpers
    nbundle::configureRotary(timeLSlider,    "f0a038", false, 375.0);
    nbundle::configureRotary(timeRSlider,    "4ea8e8", false, 375.0);
    nbundle::configureRotary(divLSlider,     "f0a038", false, 8.0);
    nbundle::configureRotary(divRSlider,     "4ea8e8", false, 6.0);
    nbundle::configureRotary(offsetSlider,   "eab354", true,  0.0);

    nbundle::configureRotary(feedbackSlider,  "eab354", false, 42.0);
    nbundle::configureRotary(crossFbSlider,   "4ea8e8", false, 0.0);
    nbundle::configureRotary(driveSlider,     "e87b4a", false, 18.0);
    nbundle::configureRotary(hpfSlider,       "e87b4a", false, 120.0);
    nbundle::configureRotary(lpfSlider,       "4ea8e8", false, 8500.0);
    nbundle::configureRotary(diffusionSlider, "42b8d4", false, 0.0);

    nbundle::configureRotary(modRateSlider,  "c78cff", false, 0.65);
    nbundle::configureRotary(modDepthSlider, "c78cff", false, 16.0);
    nbundle::configureRotary(duckSlider,     "f0a038", false, 22.0);
    nbundle::configureRotary(duckThrSlider,  "f0a038", false, -24.0);
    nbundle::configureRotary(duckRelSlider,  "f0a038", false, 180.0);

    extScBtn.getProperties().set("accent", "f0a038");
    addAndMakeVisible(extScBtn);
    extScAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::extSc, extScBtn);

    nbundle::configureRotary(widthSlider,    "4ea8e8", false, 100.0);
    nbundle::configureRotary(outputSlider,   "eab354", true,  0.0);
    nbundle::configureRotary(mixSlider,      "42c288", false, 32.0);

    killDryBtn.getProperties().set("accent", "e87b4a");
    mixLockBtn.getProperties().set("accent", "42c288");
    msModeBtn.getProperties().set("accent", "42b8d4");
    addAndMakeVisible(killDryBtn);
    addAndMakeVisible(mixLockBtn);
    addAndMakeVisible(msModeBtn);
    killDryAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::killDry, killDryBtn);
    mixLockAtt = std::make_unique<ButtonAttachment>(state, NDelay::params::mixLock, mixLockBtn);
    msModeAtt  = std::make_unique<ButtonAttachment>(state, NDelay::params::msMode,  msModeBtn);

    for (auto* s : { &timeLSlider, &timeRSlider, &divLSlider, &divRSlider, &offsetSlider,
                     &feedbackSlider, &crossFbSlider, &driveSlider, &hpfSlider, &lpfSlider, &diffusionSlider,
                     &modRateSlider, &modDepthSlider, &duckSlider, &duckThrSlider, &duckRelSlider,
                     &widthSlider, &outputSlider, &mixSlider })
    {
        addAndMakeVisible(*s);
        s->onValueChange = [this] { repaint(); };
    }

    timeLAtt     = std::make_unique<SliderAttachment>(state, NDelay::params::timeL,     timeLSlider);
    timeRAtt     = std::make_unique<SliderAttachment>(state, NDelay::params::timeR,     timeRSlider);
    divLAtt      = std::make_unique<SliderAttachment>(state, NDelay::params::divL,      divLSlider);
    divRAtt      = std::make_unique<SliderAttachment>(state, NDelay::params::divR,      divRSlider);
    offsetAtt    = std::make_unique<SliderAttachment>(state, NDelay::params::offset,    offsetSlider);

    feedbackAtt  = std::make_unique<SliderAttachment>(state, NDelay::params::feedback,  feedbackSlider);
    crossFbAtt   = std::make_unique<SliderAttachment>(state, NDelay::params::crossFb,   crossFbSlider);
    driveAtt     = std::make_unique<SliderAttachment>(state, NDelay::params::drive,     driveSlider);
    hpfAtt       = std::make_unique<SliderAttachment>(state, NDelay::params::hpf,       hpfSlider);
    lpfAtt       = std::make_unique<SliderAttachment>(state, NDelay::params::lpf,       lpfSlider);
    diffusionAtt = std::make_unique<SliderAttachment>(state, NDelay::params::diffusion, diffusionSlider);

    modRateAtt  = std::make_unique<SliderAttachment>(state, NDelay::params::modRate,  modRateSlider);
    modDepthAtt = std::make_unique<SliderAttachment>(state, NDelay::params::modDepth, modDepthSlider);
    duckAtt     = std::make_unique<SliderAttachment>(state, NDelay::params::duck,     duckSlider);
    duckThrAtt  = std::make_unique<SliderAttachment>(state, NDelay::params::duckThr,  duckThrSlider);
    duckRelAtt  = std::make_unique<SliderAttachment>(state, NDelay::params::duckRel,  duckRelSlider);

    widthAtt    = std::make_unique<SliderAttachment>(state, NDelay::params::width,    widthSlider);
    outputAtt   = std::make_unique<SliderAttachment>(state, NDelay::params::output,   outputSlider);
    mixAtt      = std::make_unique<SliderAttachment>(state, NDelay::params::mix,      mixSlider);

    // Overlay Preset Browser added last so it renders above all controls
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName = "nDelay";
        adapter.filePatterns = "*.ndelaypreset;*.xml";
        adapter.getUserDirectory = [] { return getUserPresetDir(); };
        adapter.listPresets = []() -> std::vector<nbundle::PresetEntry>
        {
            std::vector<nbundle::PresetEntry> entries;
            entries.reserve(NDelay::presets::kFactoryPresets.size() + 16);
            for (int i = 0; i < static_cast<int>(NDelay::presets::kFactoryPresets.size()); ++i)
            {
                const auto& fp = NDelay::presets::kFactoryPresets[static_cast<size_t>(i)];
                nbundle::PresetEntry e;
                e.key = "factory:" + juce::String(i);
                e.name = fp.name;
                e.category = fp.category;
                e.isUser = false;
                e.factoryIndex = i;
                entries.push_back(std::move(e));
            }
            auto userDir = getUserPresetDir();
            if (userDir.isDirectory())
            {
                auto files = userDir.findChildFiles(juce::File::findFiles, true, "*.ndelaypreset;*.xml");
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
            statusOut = "Loaded: " + entry.name + " (" + nbundle::cleanCategoryName(entry.category) + ")";
            return true;
        };
        adapter.onSaveAs = [this] { savePresetDialog(); };
        adapter.onInit = [this]
        {
            currentUserPresetPath.clear();
            int initIdx = 15;
            for (int i = 0; i < static_cast<int>(NDelay::presets::kFactoryPresets.size()); ++i)
            {
                if (juce::String(NDelay::presets::kFactoryPresets[static_cast<size_t>(i)].name) == "Init Clean Studio Delay")
                {
                    initIdx = i;
                    break;
                }
            }
            processor.setCurrentProgram(initIdx);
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
            statusOut = "Invalid nDelay preset file.";
            return false;
        };
        adapter.onPresetChanged = [this] { refreshControlStates(); };

        presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
        addChildComponent(*presetBrowser);
    }

    const float savedScale = nbundle::loadSavedUiScale("nDelay", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseWidth, kBaseHeight);
    applyUiScale(scaleIndex, false);
    refreshControlStates();
    startTimerHz(30);
}

NDelayAudioProcessorEditor::~NDelayAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void NDelayAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(sc);
    if (persist)
        nbundle::saveUiScale("nDelay", sc);
}

juce::File NDelayAudioProcessorEditor::getUserPresetDir()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("nBundle Audio")
        .getChildFile("nDelay")
        .getChildFile("Presets");
}

void NDelayAudioProcessorEditor::savePresetDialog()
{
    auto dir = getUserPresetDir();
    dir.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser>("Save nDelay Preset", dir, "*.ndelaypreset");
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc)
                             {
                                 auto f = fc.getResult();
                                 if (f != juce::File())
                                 {
                                     if (!f.hasFileExtension(".ndelaypreset"))
                                         f = f.withFileExtension(".ndelaypreset");
                                     if (processor.savePresetToFile(f))
                                     {
                                         currentUserPresetPath = f.getFullPathName();
                                         if (presetBrowser)
                                             presetBrowser->refresh();
                                         updatePresetDisplay();
                                     }
                                 }
                             });
}

void NDelayAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    juce::String cat;
    if (!isUser)
    {
        const int idx = processor.getCurrentProgram();
        if (idx >= 0 && idx < static_cast<int>(NDelay::presets::kFactoryPresets.size()))
            cat = nbundle::cleanCategoryName(NDelay::presets::kFactoryPresets[static_cast<size_t>(idx)].category);
    }
    presetDisplay.setContent(isUser ? "USER" : "FACTORY", processor.getCurrentPresetName(), cat, nbundle::theme::kGold);
}

void NDelayAudioProcessorEditor::refreshControlStates()
{
    auto& state = processor.getState();

    updatePresetDisplay();
    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);

    const int modeIdx = juce::jlimit(0, NDelay::params::kModeCount - 1,
                                     nbundle::dsp::loadInt(state, NDelay::params::mode, NDelay::params::kModeTape));
    for (int i = 0; i < NDelay::params::kModeCount; ++i)
        modeBtns[static_cast<size_t>(i)].setToggleState(i == modeIdx, juce::dontSendNotification);

    const bool syncOn = nbundle::dsp::loadBool(state, NDelay::params::sync, false);
    const bool linkOn = nbundle::dsp::loadBool(state, NDelay::params::link, true);
    const bool killDryOn = nbundle::dsp::loadBool(state, NDelay::params::killDry, false);
    const int  timeModeIdx = juce::jlimit(0, NDelay::params::kTimeModeCount - 1,
                                          nbundle::dsp::loadInt(state, NDelay::params::timeMode, NDelay::params::kTimeModeRepitch));

    timeLSlider.setVisible(!syncOn);
    timeRSlider.setVisible(!syncOn);
    divLSlider.setVisible(syncOn);
    divRSlider.setVisible(syncOn);

    timeRSlider.setEnabled(!linkOn);
    divRSlider.setEnabled(!linkOn);
    tapBtn.setEnabled(!syncOn);
    mixSlider.setEnabled(!killDryOn);

    const bool legacyPP = (modeIdx == NDelay::params::kModePingPong);
    pingPongBtn.setEnabled(!legacyPP);
    if (legacyPP)
        pingPongBtn.setToggleState(true, juce::dontSendNotification);
    else
        pingPongBtn.setToggleState(nbundle::dsp::loadBool(state, NDelay::params::pingPong, false), juce::dontSendNotification);

    const bool isFade = (timeModeIdx == NDelay::params::kTimeModeFade);
    timeModeBtn.setButtonText(NDelay::params::kTimeModeNames[static_cast<size_t>(timeModeIdx)]);
    timeModeBtn.setToggleState(isFade, juce::dontSendNotification);

    const int tapPatIdx = juce::jlimit(0, NDelay::params::kTapPatternCount - 1,
                                       nbundle::dsp::loadInt(state, NDelay::params::tapPattern, NDelay::params::kTapPatternSingle));
    tapPatternBtn.setButtonText(NDelay::params::kTapPatternNames[static_cast<size_t>(tapPatIdx)]);
    tapPatternBtn.setToggleState(tapPatIdx != NDelay::params::kTapPatternSingle, juce::dontSendNotification);

    const int pitchIdx = juce::jlimit(0, NDelay::params::kPitchFbCount - 1,
                                      nbundle::dsp::loadInt(state, NDelay::params::pitchFb, NDelay::params::kPitchFbOff));
    pitchFbBtn.setButtonText(pitchIdx == NDelay::params::kPitchFbOff
                                 ? "PITCH: OFF"
                                 : (pitchIdx == NDelay::params::kPitchFbDetune
                                        ? "DETUNE"
                                        : juce::String("PITCH ") + NDelay::params::kPitchFbNames[static_cast<size_t>(pitchIdx)]));
    pitchFbBtn.setToggleState(pitchIdx != NDelay::params::kPitchFbOff, juce::dontSendNotification);

    const bool msOn = nbundle::dsp::loadBool(state, NDelay::params::msMode, false);
    msModeBtn.setButtonText(msOn ? "M/S" : "L/R");
}

void NDelayAudioProcessorEditor::handleTapTempo()
{
    auto& state = processor.getState();
    if (nbundle::dsp::loadBool(state, NDelay::params::sync, false))
        return;

    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    if (tapCount > 0)
    {
        const double deltaMs = nowMs - tapHistoryMs[static_cast<size_t>(tapCount - 1)];
        if (deltaMs > 2500.0 || deltaMs < 15.0)
            tapCount = 0;
    }

    if (tapCount < static_cast<int>(tapHistoryMs.size()))
    {
        tapHistoryMs[static_cast<size_t>(tapCount++)] = nowMs;
    }
    else
    {
        for (size_t i = 1; i < tapHistoryMs.size(); ++i)
            tapHistoryMs[i - 1] = tapHistoryMs[i];
        tapHistoryMs.back() = nowMs;
    }

    if (tapCount >= 2)
    {
        const double totalMs = tapHistoryMs[static_cast<size_t>(tapCount - 1)] - tapHistoryMs[0];
        const double avgMs   = juce::jlimit(1.0, 2000.0, totalMs / static_cast<double>(tapCount - 1));
        nbundle::dsp::setParamPlain(state, NDelay::params::timeL, static_cast<float>(avgMs));
        if (nbundle::dsp::loadBool(state, NDelay::params::link, true))
            nbundle::dsp::setParamPlain(state, NDelay::params::timeR, static_cast<float>(avgMs));
        repaint();
    }
}

void NDelayAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inPeakL, currentMeters.inPeakR,
                          currentMeters.outPeakL, currentMeters.outPeakR,
                          currentMeters.duckGrDb, true);
    refreshControlStates();
    repaint();
}

void NDelayAudioProcessorEditor::resized()
{
    // Top Header Bar (y = 0..48, width = 1080)
    powerBtn.setBounds(124, 11, 28, 26);

    prevPresetBtn.setBounds(164, 11, 24, 26);
    presetDisplay.setBounds(191, 11, 439, 26);
    nextPresetBtn.setBounds(633, 11, 24, 26);
    savePresetBtn.setBounds(663, 11, 48, 26);

    slotABtn.setBounds(723, 11, 26, 26);
    copyABBtn.setBounds(751, 11, 22, 26);
    slotBBtn.setBounds(775, 11, 26, 26);

    undoBtn.setBounds(813, 11, 50, 26);
    redoBtn.setBounds(866, 11, 50, 26);

    freezeBtn.setBounds(928, 11, 76, 26);
    scaleBtn.setBounds(1014, 11, 52, 26);

    // Upper Deck: OLED Visualizer + MeterBridge (y = 58..252)
    if (oledDisplay)
        oledDisplay->setBounds(14, 58, 954, 194);
    meterBridge.setBounds(978, 58, 88, 194);

    // Lower Deck: 4 Module Cards (y = 264..546, height = 282)
    modeTimeCardRect     = { 14,  264, 314, 282 };
    feedbackToneCardRect = { 338, 264, 242, 282 };
    modDuckCardRect      = { 590, 264, 242, 282 };
    outputMixCardRect    = { 842, 264, 224, 282 };

    auto placeKnob = [](juce::Slider& s, int cx, int topY, int sz = 60)
    {
        s.setBounds(cx - sz / 2, topY, sz, sz);
    };

    // Card 1: MODE & TIME
    tapPatternBtn.setBounds(modeTimeCardRect.getRight() - 156, modeTimeCardRect.getY() + 7, 76, 18);
    timeModeBtn.setBounds(modeTimeCardRect.getRight() - 74, modeTimeCardRect.getY() + 7, 64, 18);

    constexpr std::array<int, 5> modeW { 48, 44, 62, 76, 48 };
    int mx = modeTimeCardRect.getX() + 10;
    for (int i = 0; i < NDelay::params::kModeCount; ++i)
    {
        modeBtns[static_cast<size_t>(i)].setBounds(mx, 296, modeW[static_cast<size_t>(i)], 24);
        mx += modeW[static_cast<size_t>(i)] + 4;
    }

    syncBtn.setBounds(modeTimeCardRect.getX() + 10,  326, 54, 22);
    linkBtn.setBounds(modeTimeCardRect.getX() + 68,  326, 52, 22);
    pingPongBtn.setBounds(modeTimeCardRect.getX() + 124, 326, 68, 22);
    tapBtn.setBounds(modeTimeCardRect.getX() + 196, 326, 48, 22);

    placeKnob(timeLSlider,  72,  394, 60);
    placeKnob(divLSlider,   72,  394, 60);
    placeKnob(timeRSlider,  171, 394, 60);
    placeKnob(divRSlider,   171, 394, 60);
    placeKnob(offsetSlider, 270, 394, 60);

    // Card 2: FEEDBACK & TONE (3x2 layout matching Card 3 spacing)
    pitchFbBtn.setBounds(feedbackToneCardRect.getRight() - 90, feedbackToneCardRect.getY() + 7, 80, 18);
    placeKnob(feedbackSlider,  382, 314, 52);
    placeKnob(crossFbSlider,   459, 314, 52);
    placeKnob(driveSlider,     536, 314, 52);
    placeKnob(hpfSlider,       382, 434, 52);
    placeKnob(lpfSlider,       459, 434, 52);
    placeKnob(diffusionSlider, 536, 434, 52);

    // Card 3: MOD & DUCKING
    extScBtn.setBounds(modDuckCardRect.getRight() - 68, modDuckCardRect.getY() + 7, 58, 18);
    placeKnob(modRateSlider,  654, 316, 60);
    placeKnob(modDepthSlider, 768, 316, 60);
    placeKnob(duckSlider,     634, 436, 52);
    placeKnob(duckThrSlider,  711, 436, 52);
    placeKnob(duckRelSlider,  788, 436, 52);

    // Card 4: OUTPUT & MIX
    msModeBtn.setBounds(outputMixCardRect.getRight() - 56, outputMixCardRect.getY() + 7, 46, 18);
    placeKnob(widthSlider,  900, 312, 56);
    placeKnob(outputSlider, 1008, 312, 56);
    placeKnob(mixSlider,    954, 414, 62);
    killDryBtn.setBounds(outputMixCardRect.getX() + 10,  512, 98, 22);
    mixLockBtn.setBounds(outputMixCardRect.getX() + 116, 512, 98, 22);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseWidth, kBaseHeight);
}

void NDelayAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Top Header Bar background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseWidth, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(48, 0.0f, static_cast<float>(kBaseWidth));

    // Brand badge
    drawBrandBadge(g, { 14, 5, 100, 38 }, "nDelay", "STUDIO DELAY");

    // 4 Lower Module Cards
    nbundle::drawCard(g, modeTimeCardRect,     "MODE & TIME",     kGold);
    nbundle::drawCard(g, feedbackToneCardRect, "FEEDBACK & TONE", kCoral);
    nbundle::drawCard(g, modDuckCardRect,      "MOD & DUCKING",   kModAccent);
    nbundle::drawCard(g, outputMixCardRect,    "OUTPUT & MIX",    kEmerald);

    auto& state = processor.getState();
    const bool syncOn = nbundle::dsp::loadBool(state, NDelay::params::sync, false);
    const bool linkOn = nbundle::dsp::loadBool(state, NDelay::params::link, true);
    const int modeIdx = juce::jlimit(0, NDelay::params::kModeCount - 1, currentMeters.mode);

    // Subtle BPM readout inside Card 1 Row 2
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText(juce::String(static_cast<int>(std::round(currentMeters.bpm))) + " BPM",
               modeTimeCardRect.getX() + 248, 326, 56, 22, juce::Justification::centredRight);

    // Bottom mode description pill in Card 1
    {
        const auto descArea = juce::Rectangle<int>(modeTimeCardRect.getX() + 10, modeTimeCardRect.getBottom() - 32,
                                                   modeTimeCardRect.getWidth() - 20, 22);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(descArea.toFloat(), 4.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(descArea.toFloat().reduced(0.5f), 4.0f, 0.8f);
        g.setFont(juce::Font(juce::FontOptions(9.5f)));
        g.setColour(kTextMuted);
        g.drawFittedText(NDelay::params::kModeDescriptions[static_cast<size_t>(modeIdx)],
                         descArea.reduced(6, 0), juce::Justification::centred, 1, 0.82f);
    }

    // Card 1: MODE & TIME readouts
    const bool msOn = nbundle::dsp::loadBool(state, NDelay::params::msMode, false);
    const juce::String lblA = msOn ? "TIME M" : "TIME L";
    const juce::String lblB = msOn ? (linkOn ? "TIME S (LNK)" : "TIME S")
                                   : (linkOn ? "TIME R (LNK)" : "TIME R");
    if (syncOn)
    {
        const int dL = juce::jlimit(0, NDelay::params::kNoteDivCount - 1,
                                    static_cast<int>(std::lround(divLSlider.getValue())));
        const int dR = linkOn ? dL : juce::jlimit(0, NDelay::params::kNoteDivCount - 1,
                                                  static_cast<int>(std::lround(divRSlider.getValue())));
        nbundle::drawKnobReadout(g, divLSlider, lblA, nbundle::dsp::kSyncDivNames[static_cast<size_t>(dL)]);
        nbundle::drawKnobReadout(g, divRSlider, lblB,
                                 nbundle::dsp::kSyncDivNames[static_cast<size_t>(dR)]);
    }
    else
    {
        nbundle::drawKnobReadout(g, timeLSlider, lblA, nbundle::fmtMs(timeLSlider.getValue()));
        nbundle::drawKnobReadout(g, timeRSlider, lblB,
                                 nbundle::fmtMs(linkOn ? timeLSlider.getValue() : timeRSlider.getValue()));
    }
    nbundle::drawKnobReadout(g, offsetSlider, "OFFSET", fmtOffsetPct(offsetSlider.getValue()));

    // Card 2: FEEDBACK & TONE readouts
    nbundle::drawKnobReadout(g, feedbackSlider,  "FEEDBACK", nbundle::fmtPct(feedbackSlider.getValue()));
    nbundle::drawKnobReadout(g, crossFbSlider,   "CROSS FB", nbundle::fmtPct(crossFbSlider.getValue()));
    nbundle::drawKnobReadout(g, driveSlider,     "DRIVE",    nbundle::fmtPct(driveSlider.getValue()));
    nbundle::drawKnobReadout(g, hpfSlider,       "HPF",      nbundle::fmtFreq(hpfSlider.getValue()));
    nbundle::drawKnobReadout(g, lpfSlider,       "LPF",      nbundle::fmtFreq(lpfSlider.getValue()));
    nbundle::drawKnobReadout(g, diffusionSlider, "DIFFUSE",  nbundle::fmtPct(diffusionSlider.getValue()));

    // Card 3: MOD & DUCKING readouts
    nbundle::drawKnobReadout(g, modRateSlider,  "MOD RATE",  fmtHzRate(modRateSlider.getValue()));
    nbundle::drawKnobReadout(g, modDepthSlider, "MOD DEPTH", nbundle::fmtPct(modDepthSlider.getValue()));
    nbundle::drawKnobReadout(g, duckSlider,     "DUCK",      nbundle::fmtPct(duckSlider.getValue()));
    nbundle::drawKnobReadout(g, duckThrSlider,  "DUCK THR",  nbundle::fmtDb(duckThrSlider.getValue(), false));
    nbundle::drawKnobReadout(g, duckRelSlider,  "DUCK REL",  nbundle::fmtMs(duckRelSlider.getValue()));

    // Card 4: OUTPUT & MIX readouts
    nbundle::drawKnobReadout(g, widthSlider,  "WIDTH",  nbundle::fmtPct(widthSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider, "OUTPUT", nbundle::fmtDb(outputSlider.getValue(), true));
    nbundle::drawKnobReadout(g, mixSlider,    "MIX",
                             currentMeters.killDryActive ? "100% WET" : nbundle::fmtPct(mixSlider.getValue()));
}

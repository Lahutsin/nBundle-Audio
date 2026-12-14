#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1060;
constexpr int kBaseHeight = 540;

juce::String fmtRateHz(double hz)
{
    return juce::String(hz, hz < 1.0 ? 2 : 1) + " Hz";
}

juce::String fmtSignedPct(double pct)
{
    const int r = static_cast<int>(std::round(pct));
    if (r > 0)
        return "+" + juce::String(r) + "%";
    return juce::String(r) + "%";
}

juce::String fmtDeg(double deg)
{
    return juce::String(static_cast<int>(std::round(deg))) + juce::String::fromUTF8("\xC2\xB0");
}

double evalVisWave(double phaseRad, double driftCycles, int mode, int voicesIdx, int lfoShapeIdx, int barberpoleIdx = 0)
{
    if (mode == NMod::params::kModePhaser && barberpoleIdx != NMod::params::kBarberpoleOff)
    {
        double u = std::fmod(phaseRad / nbundle::dsp::kTwoPi, 1.0);
        if (u < 0.0) u += 1.0;
        return (barberpoleIdx == NMod::params::kBarberpoleUp) ? (u * 2.0 - 1.0) : (1.0 - u * 2.0);
    }

    if (mode != NMod::params::kModeTremolo)
        return NMod::Processor::evalLfoWave(phaseRad, driftCycles, lfoShapeIdx);

    return NMod::Processor::evalTremoloWave(phaseRad, voicesIdx);
}
} // namespace

// ============================================================================
// Recessed OLED LFO, Phase Lissajous & Analog Tone Visualizer
// ============================================================================
ModOledDisplay::ModOledDisplay(NModAudioProcessor& proc)
    : processor(proc)
{
    juce::ignoreUnused(processor);
}

void ModOledDisplay::updateData(const NMod::MeterSnapshot& meters)
{
    snap = meters;
    animPhase += 0.05f;
    if (animPhase > juce::MathConstants<float>::twoPi)
        animPhase -= juce::MathConstants<float>::twoPi;
    repaint();
}

void ModOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();

    // Recessed OLED well
    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.18f), bounds.getX(), bounds.getY(),
                                           kSurfaceWell.brighter(0.05f), bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle(bounds, 8.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 8.0f, 1.0f);

    // Subtle top inner shadow
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.drawHorizontalLine(juce::roundToInt(bounds.getY() + 1.5f), bounds.getX() + 6.0f, bounds.getRight() - 6.0f);

    const int modeIdx       = juce::jlimit(0, NMod::params::kModeCount - 1, snap.mode);
    const int voicesIdx     = juce::jlimit(0, NMod::params::kVoicesCount - 1, snap.voicesIdx);
    const int lfoShapeIdx   = juce::jlimit(0, NMod::params::kLfoShapeCount - 1, snap.lfoShape);
    const int barberpoleIdx = juce::jlimit(0, NMod::params::kBarberpoleCount - 1, snap.barberpole);
    const juce::String modeSuffix = (modeIdx == NMod::params::kModeFlanger && snap.tzfActive)
                                        ? juce::String(" (TZF)")
                                        : (modeIdx == NMod::params::kModeTremolo && snap.harmonicTrem)
                                              ? juce::String(" (HARM)")
                                              : (modeIdx == NMod::params::kModePhaser && barberpoleIdx != NMod::params::kBarberpoleOff)
                                                    ? juce::String(barberpoleIdx == NMod::params::kBarberpoleUp ? " (BP UP)" : " (BP DN)")
                                                    : juce::String();
    const juce::String modeName = NMod::params::kModeNames[static_cast<size_t>(modeIdx)] + modeSuffix;
    const juce::String sep = juce::String::fromUTF8("   \xE2\x80\xA2   ");

    // Header telemetry strip
    const auto headerArea = bounds.reduced(14.0f, 8.0f).removeFromTop(18.0f);
    juce::String envTag;
    if (snap.envModPct >= 1.0f || snap.extSc)
    {
        envTag = sep + (snap.envInvert ? "DUCK: " : "ENV: ") + nbundle::fmtPct(snap.envModPct)
               + (snap.extSc ? " [SC]" : "");
    }
    juce::String status = modeName
                        + sep + (snap.syncActive
                                     ? (juce::String(static_cast<int>(std::round(snap.bpm))) + " BPM (" + fmtRateHz(snap.effectiveRateHz) + ")")
                                     : fmtRateHz(snap.effectiveRateHz))
                        + sep + "DEPTH: " + nbundle::fmtPct(snap.depthPct)
                        + sep + "FB: " + fmtSignedPct(snap.feedbackPct)
                        + envTag
                        + sep + "SPREAD: " + fmtDeg(snap.spreadDeg)
                        + sep + "HPF: " + nbundle::fmtFreq(snap.hpfHz);

    g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    g.setColour(kGold);
    g.drawFittedText(status, headerArea.toNearestInt(), juce::Justification::centredLeft, 1, 0.85f);

    // Content area below header
    auto content = bounds.reduced(12.0f, 8.0f).withTrimmedTop(22.0f);

    // Right panel: Analog Tone / Sub-HPF indicator (196 px)
    const auto toneBox = content.removeFromRight(196.0f);
    content.removeFromRight(10.0f);

    // Middle-right panel: L/R Phase Lissajous Scope (156 px)
    const auto lissBox = content.removeFromRight(156.0f);
    content.removeFromRight(10.0f);

    // Main left panel: Dual L/R LFO Waveform Scope
    const auto waveBox = content;

    // ------------------------------------------------------------------------
    // 1. Main L/R LFO Waveform Scope
    // ------------------------------------------------------------------------
    {
        g.setColour(juce::Colour(0xff0c1017));
        g.fillRoundedRectangle(waveBox, 6.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(waveBox, 6.0f, 0.9f);

        const auto plot = waveBox.reduced(10.0f, 8.0f).withTrimmedTop(14.0f).withTrimmedBottom(14.0f);

        // Title & voice badge
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("STEREO LFO MODULATION", waveBox.getX() + 10.0f, waveBox.getY() + 4.0f, 160.0f, 12.0f, juce::Justification::left);

        juce::String voiceBadge;
        if (modeIdx == NMod::params::kModePhaser)
        {
            voiceBadge = juce::String(NMod::params::kPhaserStages[static_cast<size_t>(voicesIdx)]) + " STG • "
                       + (barberpoleIdx != NMod::params::kBarberpoleOff
                              ? juce::String(barberpoleIdx == NMod::params::kBarberpoleUp ? "BARBER UP" : "BARBER DN")
                              : juce::String(NMod::params::kLfoShapeNames[static_cast<size_t>(lfoShapeIdx)]));
        }
        else if (modeIdx == NMod::params::kModeTremolo)
        {
            static constexpr std::array<const char*, 4> kWaveNames { "OPTICAL SINE", "TUBE BIAS", "VINTAGE TRI", "CHOP TRAP" };
            voiceBadge = juce::String(kWaveNames[static_cast<size_t>(voicesIdx)])
                       + (snap.harmonicTrem ? " • HARM" : "");
        }
        else
            voiceBadge = juce::String(NMod::params::kVoiceCounts[static_cast<size_t>(voicesIdx)]) + " V • "
                       + NMod::params::kLfoShapeNames[static_cast<size_t>(lfoShapeIdx)];

        g.setColour(kModAccent.withAlpha(0.92f));
        g.drawText(voiceBadge, waveBox.getRight() - 160.0f, waveBox.getY() + 4.0f, 150.0f, 12.0f, juce::Justification::right);

        // Oscilloscope grid
        g.setColour(juce::Colour(0xff191f2c));
        for (int row = 0; row <= 4; ++row)
        {
            const float gy = plot.getY() + plot.getHeight() * (static_cast<float>(row) * 0.25f);
            g.drawHorizontalLine(juce::roundToInt(gy), plot.getX(), plot.getRight());
        }
        for (int col = 1; col < 8; ++col)
        {
            const float gx = plot.getX() + plot.getWidth() * (static_cast<float>(col) / 8.0f);
            g.drawVerticalLine(juce::roundToInt(gx), plot.getY(), plot.getBottom());
        }

        // Center zero line
        const float midY = plot.getCentreY();
        g.setColour(juce::Colour(0xff283142));
        g.drawHorizontalLine(juce::roundToInt(midY), plot.getX(), plot.getRight());

        const float depthScale = std::max(0.08f, snap.depthPct * 0.01f);
        const float ampY       = plot.getHeight() * 0.44f * depthScale;
        const double spreadRad = static_cast<double>(snap.spreadDeg) * nbundle::dsp::kPi / 180.0;
        const double basePh    = static_cast<double>(snap.lfoPhaseL);
        const double baseDrift = static_cast<double>(snap.driftPos);
        const double driftSpr  = (spreadRad / nbundle::dsp::kTwoPi) * 2.5;

        // Secondary ghost voice traces in multi-voice Chorus/Dimension
        if ((modeIdx == NMod::params::kModeChorus || modeIdx == NMod::params::kModeDimension) && voicesIdx >= 1)
        {
            const int nVoices = NMod::params::kVoiceCounts[static_cast<size_t>(voicesIdx)];
            const int ghosts  = std::min(4, nVoices - 1);
            for (int v = 1; v <= ghosts; ++v)
            {
                const double vOff = (static_cast<double>(v) / static_cast<double>(nVoices)) * nbundle::dsp::kTwoPi;
                const double vDriftOff = static_cast<double>(v) * 3.73;
                juce::Path ghostPath;
                constexpr int pts = 96;
                for (int i = 0; i <= pts; ++i)
                {
                    const float norm = static_cast<float>(i) / static_cast<float>(pts);
                    const double ph  = basePh + static_cast<double>(norm) * nbundle::dsp::kTwoPi * 2.0 + vOff;
                    const double dr  = baseDrift + static_cast<double>(norm) * 2.0 + vDriftOff;
                    const float x    = plot.getX() + norm * plot.getWidth();
                    const float y    = midY - static_cast<float>(NMod::Processor::evalLfoWave(ph, dr, lfoShapeIdx)) * ampY * 0.85f;
                    if (i == 0) ghostPath.startNewSubPath(x, y);
                    else        ghostPath.lineTo(x, y);
                }
                g.setColour(kModAccent.withAlpha(0.16f));
                g.strokePath(ghostPath, juce::PathStrokeType(1.1f));
            }
        }

        // Primary L (Gold) and R (Sky) LFO curves (2 full cycles across plot)
        juce::Path pathL, pathR, fillL;
        constexpr int pts = 140;
        for (int i = 0; i <= pts; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(pts);
            const double ph  = basePh + static_cast<double>(norm) * nbundle::dsp::kTwoPi * 2.0;
            const double dr  = baseDrift + static_cast<double>(norm) * 2.0;
            const double vL  = evalVisWave(ph, dr, modeIdx, voicesIdx, lfoShapeIdx, barberpoleIdx);
            const double vR  = evalVisWave(ph + spreadRad, dr + driftSpr, modeIdx, voicesIdx, lfoShapeIdx, barberpoleIdx);

            const float x  = plot.getX() + norm * plot.getWidth();
            const float yL = midY - static_cast<float>(vL) * ampY;
            const float yR = midY - static_cast<float>(vR) * ampY;

            if (i == 0)
            {
                pathL.startNewSubPath(x, yL);
                pathR.startNewSubPath(x, yR);
                fillL.startNewSubPath(x, midY);
                fillL.lineTo(x, yL);
            }
            else
            {
                pathL.lineTo(x, yL);
                pathR.lineTo(x, yR);
                fillL.lineTo(x, yL);
            }
        }
        fillL.lineTo(plot.getRight(), midY);
        fillL.closeSubPath();

        // Subtle gold area fill under Left curve
        g.setColour(kGold.withAlpha(0.10f));
        g.fillPath(fillL);

        // Glow + crisp Right curve
        g.setColour(kSky.withAlpha(0.24f));
        g.strokePath(pathR, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(kSky.withAlpha(0.92f));
        g.strokePath(pathR, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Glow + crisp Left curve
        g.setColour(kGold.withAlpha(0.25f));
        g.strokePath(pathL, juce::PathStrokeType(4.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(kGold);
        g.strokePath(pathL, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Live phase markers at left edge (t = 0)
        const float dotLY = midY - snap.lfoValL * ampY;
        const float dotRY = midY - snap.lfoValR * ampY;
        g.setColour(kSky);
        g.fillEllipse(plot.getX() - 3.5f, dotRY - 3.5f, 7.0f, 7.0f);
        g.setColour(kGoldBright);
        g.fillEllipse(plot.getX() - 4.0f, dotLY - 4.0f, 8.0f, 8.0f);

        // Bottom legend
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kGold);
        g.drawText("L CH", juce::roundToInt(plot.getX()), juce::roundToInt(waveBox.getBottom() - 15.0f), 40, 11, juce::Justification::left);
        g.setColour(kSky);
        g.drawText("R CH (+" + fmtDeg(snap.spreadDeg) + ")", juce::roundToInt(plot.getX() + 44.0f),
                   juce::roundToInt(waveBox.getBottom() - 15.0f), 110, 11, juce::Justification::left);

        if (std::abs(snap.feedbackPct) >= 1.0f)
        {
            g.setColour(snap.feedbackPct >= 0.0f ? kAmber : kCyan);
            g.drawText((snap.feedbackPct >= 0.0f ? "POS FB " : "NEG FB ") + fmtSignedPct(snap.feedbackPct),
                       juce::roundToInt(plot.getRight() - 110.0f), juce::roundToInt(waveBox.getBottom() - 15.0f),
                       110, 11, juce::Justification::right);
        }
    }

    // ------------------------------------------------------------------------
    // 2. L/R Phase Lissajous Scope
    // ------------------------------------------------------------------------
    {
        g.setColour(juce::Colour(0xff0c1017));
        g.fillRoundedRectangle(lissBox, 6.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(lissBox, 6.0f, 0.9f);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("PHASE LISSAJOUS", lissBox.getX() + 8.0f, lissBox.getY() + 4.0f, lissBox.getWidth() - 16.0f, 12.0f, juce::Justification::centred);

        const auto scopeArea = lissBox.reduced(14.0f, 10.0f).withTrimmedTop(12.0f).withTrimmedBottom(8.0f);
        const float r = std::min(scopeArea.getWidth(), scopeArea.getHeight()) * 0.48f;
        const auto c  = scopeArea.getCentre();

        // Crosshair & reference circle
        g.setColour(juce::Colour(0xff1b2230));
        g.drawEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f, 1.0f);
        g.drawLine(c.x - r, c.y, c.x + r, c.y, 0.8f);
        g.drawLine(c.x, c.y - r, c.x, c.y + r, 0.8f);

        // Lissajous orbit for current spread & depth
        const float scale      = r * std::max(0.18f, snap.depthPct * 0.01f);
        const double spreadRad = static_cast<double>(snap.spreadDeg) * nbundle::dsp::kPi / 180.0;

        juce::Path orbit;
        constexpr int lissPts = 96;
        const double baseDrift = static_cast<double>(snap.driftPos);
        const double driftSpr  = (spreadRad / nbundle::dsp::kTwoPi) * 2.5;
        for (int i = 0; i <= lissPts; ++i)
        {
            const double norm = static_cast<double>(i) / static_cast<double>(lissPts);
            const double ph = norm * nbundle::dsp::kTwoPi;
            const double dr = baseDrift + norm * 2.0;
            const float lx  = static_cast<float>(evalVisWave(ph, dr, modeIdx, voicesIdx, lfoShapeIdx, barberpoleIdx));
            const float ry  = static_cast<float>(evalVisWave(ph + spreadRad, dr + driftSpr, modeIdx, voicesIdx, lfoShapeIdx, barberpoleIdx));
            const float px  = c.x + lx * scale;
            const float py  = c.y - ry * scale;
            if (i == 0) orbit.startNewSubPath(px, py);
            else        orbit.lineTo(px, py);
        }

        g.setColour(kModAccent.withAlpha(0.24f));
        g.strokePath(orbit, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(kModAccent.withAlpha(0.88f));
        g.strokePath(orbit, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Live phase dot
        const float dotX = c.x + snap.lfoValL * scale;
        const float dotY = c.y - snap.lfoValR * scale;
        g.setColour(kGold.withAlpha(0.35f));
        g.fillEllipse(dotX - 7.0f, dotY - 7.0f, 14.0f, 14.0f);
        g.setColour(kGoldBright);
        g.fillEllipse(dotX - 3.5f, dotY - 3.5f, 7.0f, 7.0f);

        g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
        g.setColour(kTextDim);
        g.drawText("SPREAD " + fmtDeg(snap.spreadDeg), lissBox.getX() + 6.0f, lissBox.getBottom() - 15.0f,
                   lissBox.getWidth() - 12.0f, 11.0f, juce::Justification::centred);
    }

    // ------------------------------------------------------------------------
    // 3. Analog Tone (HPF Sub-Protection + BBD Warmth Curve)
    // ------------------------------------------------------------------------
    {
        g.setColour(juce::Colour(0xff0c1017));
        g.fillRoundedRectangle(toneBox, 6.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(toneBox, 6.0f, 0.9f);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("ANALOG TONE & HPF", toneBox.getX() + 8.0f, toneBox.getY() + 4.0f, toneBox.getWidth() - 16.0f, 12.0f, juce::Justification::left);

        const auto fPlot = toneBox.reduced(9.0f, 6.0f).withTrimmedTop(15.0f).withTrimmedBottom(44.0f);

        // Subtle horizontal grid
        g.setColour(juce::Colour(0xff1a202d));
        g.drawHorizontalLine(juce::roundToInt(fPlot.getY() + fPlot.getHeight() * 0.25f), fPlot.getX(), fPlot.getRight());
        g.drawHorizontalLine(juce::roundToInt(fPlot.getY() + fPlot.getHeight() * 0.65f), fPlot.getX(), fPlot.getRight());

        constexpr double visSr = 48000.0;
        const double w = std::clamp(static_cast<double>(snap.warmthPct) * 0.01, 0.0, 1.0);
        const double lpfHz = 19000.0 * std::pow(2900.0 / 19000.0, w);

        nbundle::dsp::Biquad64 hpBq, lpBq, preBq;
        if (snap.hpfHz > 21.0f) hpBq.setHighpass(visSr, snap.hpfHz, 0.7071);
        if (w > 0.005)
        {
            lpBq.setLowpass(visSr, lpfHz, 0.7071 + w * 0.22);
            preBq.setShelf(visSr, 320.0, 0.7071, w * 1.4, false);
        }

        const double logMin = std::log10(20.0);
        const double logMax = std::log10(20000.0);

        // Shaded clean mono sub-bass protection zone (< HPF)
        if (snap.hpfHz > 21.0f)
        {
            const float hpfNorm = static_cast<float>((std::log10(static_cast<double>(snap.hpfHz)) - logMin) / (logMax - logMin));
            const float hpfX    = fPlot.getX() + std::clamp(hpfNorm, 0.0f, 1.0f) * fPlot.getWidth();
            g.setColour(kSky.withAlpha(0.14f));
            g.fillRect(fPlot.getX(), fPlot.getY(), hpfX - fPlot.getX(), fPlot.getHeight());
            g.setColour(kSky.withAlpha(0.65f));
            g.drawVerticalLine(juce::roundToInt(hpfX), fPlot.getY(), fPlot.getBottom());
        }

        juce::Path respPath, fillPath;
        constexpr int fPts = 56;
        for (int i = 0; i <= fPts; ++i)
        {
            const double norm = static_cast<double>(i) / static_cast<double>(fPts);
            const double freq = std::pow(10.0, logMin + norm * (logMax - logMin));
            const double mag  = hpBq.magnitudeAt(freq, visSr)
                              * lpBq.magnitudeAt(freq, visSr)
                              * preBq.magnitudeAt(freq, visSr);
            const double db   = juce::jlimit(-20.0, 4.0, 20.0 * std::log10(std::max(1.0e-5, mag)));
            const float x     = fPlot.getX() + static_cast<float>(norm) * fPlot.getWidth();
            const float yNorm = static_cast<float>((4.0 - db) / 24.0);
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

        g.setColour(kCoral.withAlpha(0.16f));
        g.fillPath(fillPath);
        g.setColour(kCoral.withAlpha(0.92f));
        g.strokePath(respPath, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Bottom telemetry bars (Warmth & Width)
        const float barY1 = fPlot.getBottom() + 8.0f;
        const float barY2 = barY1 + 16.0f;
        const float barX  = toneBox.getX() + 9.0f;
        const float barW  = toneBox.getWidth() - 18.0f;

        auto drawMiniBar = [&](float y, const juce::String& label, const juce::String& valStr, float frac, juce::Colour col)
        {
            g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
            g.setColour(kTextMuted);
            g.drawText(label, juce::roundToInt(barX), juce::roundToInt(y), 60, 10, juce::Justification::left);
            g.setColour(col);
            g.drawText(valStr, juce::roundToInt(barX + barW - 44.0f), juce::roundToInt(y), 44, 10, juce::Justification::right);

            const float trackX = barX + 54.0f;
            const float trackW = barW - 102.0f;
            g.setColour(juce::Colour(0xff1c2230));
            g.fillRoundedRectangle(trackX, y + 3.0f, trackW, 4.5f, 2.0f);
            g.setColour(col);
            g.fillRoundedRectangle(trackX, y + 3.0f, trackW * std::clamp(frac, 0.0f, 1.0f), 4.5f, 2.0f);
        };

        drawMiniBar(barY1, "WARMTH", nbundle::fmtPct(snap.warmthPct), snap.warmthPct * 0.01f, kCoral);
        drawMiniBar(barY2, "WIDTH",  nbundle::fmtPct(snap.widthPct),  snap.widthPct * 0.005f, kEmerald);
    }
}

// ============================================================================
// NModAudioProcessorEditor
// ============================================================================
NModAudioProcessorEditor::NModAudioProcessorEditor(NModAudioProcessor& p)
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
    powerAtt = std::make_unique<ButtonAttachment>(state, NMod::params::power, powerBtn);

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

    syncBtn.getProperties().set("accent", "4ea8e8");
    syncBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(syncBtn);
    syncAtt = std::make_unique<ButtonAttachment>(state, NMod::params::sync, syncBtn);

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
    scaleBtn.onClick  = [this] { applyUiScale((scaleIndex + 1) % 4); };

    // Upper OLED & shared MeterBridge
    oledDisplay = std::make_unique<ModOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: MODE & LFO buttons
    for (int i = 0; i < NMod::params::kModeCount; ++i)
    {
        auto& b = modeBtns[static_cast<size_t>(i)];
        b.setButtonText(NMod::params::kModeShortNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NMod::params::mode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    for (int i = 0; i < NMod::params::kVoicesCount; ++i)
    {
        auto& b = voicesBtns[static_cast<size_t>(i)];
        b.setButtonText(NMod::params::kVoiceLabels[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "c78cff");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NMod::params::voices, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    for (int i = 0; i < NMod::params::kLfoShapeCount; ++i)
    {
        auto& b = lfoShapeBtns[static_cast<size_t>(i)];
        b.setButtonText(NMod::params::kLfoShapeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "4ea8e8");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NMod::params::lfoShape, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    // Configure rotaries via shared NBundleLookAndFeel helpers
    tzfBtn.getProperties().set("accent", "eab354");
    tzfBtn.getProperties().set("solidOn", true);
    tzfBtn.setTooltip("True Through-Zero Flanger (time-aligned dry & sub delay compensation)");
    addAndMakeVisible(tzfBtn);
    tzfAtt = std::make_unique<ButtonAttachment>(state, NMod::params::tzf, tzfBtn);

    harmTremBtn.getProperties().set("accent", "e87b4a");
    harmTremBtn.getProperties().set("solidOn", true);
    harmTremBtn.setTooltip("Harmonic Tremolo (opposite-phase LR4 low/high band modulation)");
    addAndMakeVisible(harmTremBtn);
    harmTremAtt = std::make_unique<ButtonAttachment>(state, NMod::params::harmonicTrem, harmTremBtn);

    barberpoleBtn.getProperties().set("accent", "c78cff");
    barberpoleBtn.getProperties().set("solidOn", true);
    barberpoleBtn.setTooltip("Barberpole Infinite-Sweep Phaser (OFF / UP / DOWN Shepard-tone quadrature allpass banks)");
    barberpoleBtn.onClick = [this]
    {
        const int cur = juce::jlimit(0, NMod::params::kBarberpoleCount - 1,
                                     nbundle::dsp::loadInt(processor.getState(), NMod::params::barberpole, 0));
        const int next = (cur + 1) % NMod::params::kBarberpoleCount;
        nbundle::dsp::setParamPlain(processor.getState(), NMod::params::barberpole, static_cast<float>(next));
        refreshControlStates();
    };
    addAndMakeVisible(barberpoleBtn);

    extScBtn.getProperties().set("accent", "4ea8e8");
    extScBtn.getProperties().set("solidOn", true);
    extScBtn.setTooltip("External Sidechain Input for Envelope Follower");
    addAndMakeVisible(extScBtn);
    extScAtt = std::make_unique<ButtonAttachment>(state, NMod::params::extSc, extScBtn);

    envDuckBtn.getProperties().set("accent", "42c288");
    envDuckBtn.getProperties().set("solidOn", true);
    envDuckBtn.setTooltip("Invert Envelope Follower to Duck modulation depth & rate on loud signals");
    envDuckBtn.onClick = [this] { repaint(); };
    addAndMakeVisible(envDuckBtn);
    envDuckAtt = std::make_unique<ButtonAttachment>(state, NMod::params::envInvert, envDuckBtn);

    nbundle::configureRotary(rateSlider,       "eab354", false, 0.55);
    nbundle::configureRotary(syncDivSlider,    "4ea8e8", false, 8.0);
    nbundle::configureRotary(spreadSlider,     "4ea8e8", false, 110.0);

    nbundle::configureRotary(depthSlider,      "c78cff", false, 62.0);
    nbundle::configureRotary(feedbackSlider,   "f0a038", true,  14.0);
    nbundle::configureRotary(envSlider,        "42c288", false, 0.0);

    nbundle::configureRotary(centerFreqSlider, "eab354", false, 50.0);
    nbundle::configureRotary(warmthSlider,     "e87b4a", false, 42.0);
    nbundle::configureRotary(hpfSlider,        "4ea8e8", false, 95.0);

    nbundle::configureRotary(widthSlider,      "4ea8e8", false, 120.0);
    nbundle::configureRotary(mixSlider,        "42c288", false, 50.0);
    nbundle::configureRotary(outputSlider,     "eab354", true,  0.0);

    for (auto* s : { &rateSlider, &syncDivSlider, &spreadSlider,
                     &depthSlider, &feedbackSlider, &envSlider,
                     &centerFreqSlider, &warmthSlider, &hpfSlider,
                     &widthSlider, &mixSlider, &outputSlider })
    {
        addAndMakeVisible(*s);
        s->onValueChange = [this] { repaint(); };
    }

    rateAtt       = std::make_unique<SliderAttachment>(state, NMod::params::rate,       rateSlider);
    syncDivAtt    = std::make_unique<SliderAttachment>(state, NMod::params::syncDiv,    syncDivSlider);
    spreadAtt     = std::make_unique<SliderAttachment>(state, NMod::params::spread,     spreadSlider);

    depthAtt      = std::make_unique<SliderAttachment>(state, NMod::params::depth,      depthSlider);
    feedbackAtt   = std::make_unique<SliderAttachment>(state, NMod::params::feedback,   feedbackSlider);
    envAtt        = std::make_unique<SliderAttachment>(state, NMod::params::envMod,     envSlider);

    centerFreqAtt = std::make_unique<SliderAttachment>(state, NMod::params::centerFreq, centerFreqSlider);
    warmthAtt     = std::make_unique<SliderAttachment>(state, NMod::params::warmth,     warmthSlider);
    hpfAtt        = std::make_unique<SliderAttachment>(state, NMod::params::hpf,        hpfSlider);

    widthAtt      = std::make_unique<SliderAttachment>(state, NMod::params::width,      widthSlider);
    mixAtt        = std::make_unique<SliderAttachment>(state, NMod::params::mix,        mixSlider);
    outputAtt     = std::make_unique<SliderAttachment>(state, NMod::params::output,     outputSlider);

    // Overlay Preset Browser added last so it renders above all controls
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName   = "nMod";
        adapter.filePatterns = "*.nmodpreset;*.xml";
        adapter.listPresets  = []() -> std::vector<nbundle::PresetEntry>
        {
            std::vector<nbundle::PresetEntry> out;
            out.reserve(NMod::presets::kFactoryPresets.size() + 16);
            for (size_t i = 0; i < NMod::presets::kFactoryPresets.size(); ++i)
            {
                const auto& fp = NMod::presets::kFactoryPresets[i];
                nbundle::PresetEntry e;
                e.key          = "factory:" + juce::String(static_cast<int>(i));
                e.name         = fp.name;
                e.category     = fp.category;
                e.isUser       = false;
                e.factoryIndex = static_cast<int>(i);
                out.push_back(std::move(e));
            }
            const auto dir = getUserPresetDir();
            if (dir.isDirectory())
            {
                juce::Array<juce::File> files;
                dir.findChildFiles(files, juce::File::findFiles, false, "*.nmodpreset;*.xml");
                files.sort();
                for (const auto& f : files)
                {
                    nbundle::PresetEntry e;
                    e.key      = "user:" + f.getFullPathName();
                    e.name     = f.getFileNameWithoutExtension();
                    e.category = nbundle::PresetBrowser::kUserCategory;
                    e.isUser   = true;
                    e.file     = f;
                    out.push_back(std::move(e));
                }
            }
            return out;
        };
        adapter.getCurrentKey = [this]() -> juce::String
        {
            if (currentUserPresetPath.isNotEmpty())
                return "user:" + currentUserPresetPath;
            return "factory:" + juce::String(processor.getCurrentProgram());
        };
        adapter.loadPreset = [this](const nbundle::PresetEntry& e, juce::String& statusOut) -> bool
        {
            if (e.isUser)
            {
                if (processor.loadPresetFromFile(e.file))
                {
                    currentUserPresetPath = e.file.getFullPathName();
                    statusOut = "Loaded user preset: " + e.name;
                    refreshControlStates();
                    return true;
                }
                statusOut = "Failed to load preset.";
                return false;
            }
            currentUserPresetPath.clear();
            processor.setCurrentProgram(e.factoryIndex);
            statusOut = "Loaded: " + e.name;
            refreshControlStates();
            return true;
        };
        adapter.onSaveAs = [this] { savePresetDialog(); };
        adapter.onInit   = [this]
        {
            currentUserPresetPath.clear();
            int initIdx = static_cast<int>(NMod::presets::kFactoryPresets.size()) - 1;
            for (size_t i = 0; i < NMod::presets::kFactoryPresets.size(); ++i)
            {
                if (juce::String(NMod::presets::kFactoryPresets[i].name).startsWithIgnoreCase("Init"))
                {
                    initIdx = static_cast<int>(i);
                    break;
                }
            }
            processor.setCurrentProgram(initIdx);
            refreshControlStates();
        };
        adapter.importPreset = [this](const juce::File& file, juce::String& statusOut) -> bool
        {
            if (processor.loadPresetFromFile(file))
            {
                const auto dest = getUserPresetDir().getChildFile(file.getFileName());
                file.copyFileTo(dest);
                currentUserPresetPath = dest.getFullPathName();
                statusOut = "Imported: " + file.getFileNameWithoutExtension();
                refreshControlStates();
                return true;
            }
            statusOut = "Invalid preset file.";
            return false;
        };
        adapter.getUserDirectory = [] { return getUserPresetDir(); };
        adapter.onPresetChanged  = [this] { updatePresetDisplay(); };

        presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
        addChildComponent(*presetBrowser);
        presetBrowser->refresh();
    }

    setResizable(false, false);
    applyUiScale(1);
    refreshControlStates();
    updatePresetDisplay();
    startTimerHz(30);
}

NModAudioProcessorEditor::~NModAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NModAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nMod")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NModAudioProcessorEditor::applyUiScale(int newScaleIndex)
{
    static constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.50f };
    static constexpr std::array<const char*, 4> kLabels { "75%", "100%", "125%", "150%" };

    scaleIndex = juce::jlimit(0, 3, newScaleIndex);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(kLabels[static_cast<size_t>(scaleIndex)]);
    setSize(juce::roundToInt(kBaseWidth * sc), juce::roundToInt(kBaseHeight * sc));
    setTransform(juce::AffineTransform::scale(sc));
    setSize(kBaseWidth, kBaseHeight);
    if (auto* peer = getPeer())
        peer->setBounds(peer->getBounds().withSize(juce::roundToInt(kBaseWidth * sc),
                                                   juce::roundToInt(kBaseHeight * sc)), false);
}

void NModAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nMod Preset",
        getUserPresetDir().getChildFile("My Mod Preset.nmodpreset"),
        "*.nmodpreset");

    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc)
                             {
                                 auto target = fc.getResult();
                                 if (target == juce::File())
                                     return;
                                 if (!target.hasFileExtension(".nmodpreset"))
                                     target = target.withFileExtension(".nmodpreset");
                                 if (processor.savePresetToFile(target))
                                 {
                                     currentUserPresetPath = target.getFullPathName();
                                     if (presetBrowser)
                                         presetBrowser->refresh();
                                     updatePresetDisplay();
                                 }
                             });
}

void NModAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    const juce::String tag = isUser ? "USER" : "FACTORY";
    juce::String detail;
    if (!isUser)
    {
        const int idx = processor.getCurrentProgram();
        if (idx >= 0 && idx < static_cast<int>(NMod::presets::kFactoryPresets.size()))
            detail = NMod::presets::kFactoryPresets[static_cast<size_t>(idx)].category;
    }
    else
    {
        detail = "User";
    }

    presetDisplay.setContent(tag, processor.getCurrentPresetName(), detail,
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NModAudioProcessorEditor::refreshControlStates()
{
    auto& state = processor.getState();
    const int  modeIdx       = juce::jlimit(0, NMod::params::kModeCount - 1, nbundle::dsp::loadInt(state, NMod::params::mode, 0));
    const int  voicesIdx     = juce::jlimit(0, NMod::params::kVoicesCount - 1, nbundle::dsp::loadInt(state, NMod::params::voices, 1));
    const int  lfoShapeIdx   = juce::jlimit(0, NMod::params::kLfoShapeCount - 1, nbundle::dsp::loadInt(state, NMod::params::lfoShape, 0));
    const int  barberpoleIdx = juce::jlimit(0, NMod::params::kBarberpoleCount - 1, nbundle::dsp::loadInt(state, NMod::params::barberpole, 0));
    const bool syncOn        = nbundle::dsp::loadBool(state, NMod::params::sync, false);
    const bool harmTremOn    = nbundle::dsp::loadBool(state, NMod::params::harmonicTrem, false);

    for (int i = 0; i < NMod::params::kModeCount; ++i)
        modeBtns[static_cast<size_t>(i)].setToggleState(i == modeIdx, juce::dontSendNotification);

    static constexpr std::array<const char*, 4> kTremLabels { "SIN", "BIAS", "TRI", "CHOP" };
    for (int i = 0; i < NMod::params::kVoicesCount; ++i)
    {
        auto& b = voicesBtns[static_cast<size_t>(i)];
        b.setToggleState(i == voicesIdx, juce::dontSendNotification);
        if (modeIdx == NMod::params::kModePhaser)
            b.setButtonText(NMod::params::kStageLabels[static_cast<size_t>(i)]);
        else if (modeIdx == NMod::params::kModeTremolo)
            b.setButtonText(kTremLabels[static_cast<size_t>(i)]);
        else
            b.setButtonText(NMod::params::kVoiceLabels[static_cast<size_t>(i)]);
    }

    const bool globalLfoActive = (modeIdx != NMod::params::kModeTremolo)
                              && !(modeIdx == NMod::params::kModePhaser && barberpoleIdx != NMod::params::kBarberpoleOff);
    for (int i = 0; i < NMod::params::kLfoShapeCount; ++i)
    {
        auto& b = lfoShapeBtns[static_cast<size_t>(i)];
        b.setToggleState(i == lfoShapeIdx, juce::dontSendNotification);
        b.setEnabled(globalLfoActive);
        b.setAlpha(globalLfoActive ? 1.0f : 0.35f);
    }

    rateSlider.setVisible(!syncOn);
    syncDivSlider.setVisible(syncOn);
    tzfBtn.setVisible(modeIdx == NMod::params::kModeFlanger);
    harmTremBtn.setVisible(modeIdx == NMod::params::kModeTremolo);
    barberpoleBtn.setVisible(modeIdx == NMod::params::kModePhaser);
    barberpoleBtn.setButtonText(NMod::params::kBarberpoleShortNames[static_cast<size_t>(barberpoleIdx)]);
    barberpoleBtn.setToggleState(barberpoleIdx != NMod::params::kBarberpoleOff, juce::dontSendNotification);

    const bool manualActive = (modeIdx != NMod::params::kModeTremolo) || harmTremOn;
    centerFreqSlider.setAlpha(manualActive ? 1.0f : 0.45f);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);

    updatePresetDisplay();
    repaint();
}

void NModAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeters();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);

    meterBridge.setLevels(currentMeters.inDbL, currentMeters.inDbR,
                          currentMeters.outDbL, currentMeters.outDbR,
                          0.0f, false);

    // Keep sync visibility & button toggles synced with host automation
    auto& state = processor.getState();
    const bool syncOn        = nbundle::dsp::loadBool(state, NMod::params::sync, false);
    const int  modeIdx       = juce::jlimit(0, NMod::params::kModeCount - 1, nbundle::dsp::loadInt(state, NMod::params::mode, 0));
    const int  voicesIdx     = juce::jlimit(0, NMod::params::kVoicesCount - 1, nbundle::dsp::loadInt(state, NMod::params::voices, 1));
    const int  lfoShapeIdx   = juce::jlimit(0, NMod::params::kLfoShapeCount - 1, nbundle::dsp::loadInt(state, NMod::params::lfoShape, 0));
    const int  barberpoleIdx = juce::jlimit(0, NMod::params::kBarberpoleCount - 1, nbundle::dsp::loadInt(state, NMod::params::barberpole, 0));
    const bool harmTremOn    = nbundle::dsp::loadBool(state, NMod::params::harmonicTrem, false);
    const bool manualActive  = (modeIdx != NMod::params::kModeTremolo) || harmTremOn;

    if (rateSlider.isVisible() == syncOn
        || !modeBtns[static_cast<size_t>(modeIdx)].getToggleState()
        || !voicesBtns[static_cast<size_t>(voicesIdx)].getToggleState()
        || !lfoShapeBtns[static_cast<size_t>(lfoShapeIdx)].getToggleState()
        || barberpoleBtn.getButtonText() != NMod::params::kBarberpoleShortNames[static_cast<size_t>(barberpoleIdx)]
        || (centerFreqSlider.getAlpha() > 0.7f) != manualActive)
    {
        refreshControlStates();
    }
}

void NModAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    // 1. Header bar (50 px)
    auto header = area.removeFromTop(50).reduced(14, 10);
    header.removeFromLeft(154); // Brand badge space

    powerBtn.setBounds(header.removeFromLeft(30));
    header.removeFromLeft(10);

    // Right-aligned header controls
    scaleBtn.setBounds(header.removeFromRight(52));
    header.removeFromRight(8);
    syncBtn.setBounds(header.removeFromRight(58));
    header.removeFromRight(10);

    redoBtn.setBounds(header.removeFromRight(46));
    header.removeFromRight(4);
    undoBtn.setBounds(header.removeFromRight(46));
    header.removeFromRight(10);

    slotBBtn.setBounds(header.removeFromRight(26));
    header.removeFromRight(3);
    copyABBtn.setBounds(header.removeFromRight(22));
    header.removeFromRight(3);
    slotABtn.setBounds(header.removeFromRight(26));
    header.removeFromRight(12);

    // Preset bar takes remaining middle space
    savePresetBtn.setBounds(header.removeFromRight(48));
    header.removeFromRight(4);
    nextPresetBtn.setBounds(header.removeFromRight(26));
    header.removeFromRight(4);
    prevPresetBtn.setBounds(header.removeFromLeft(26));
    header.removeFromLeft(4);
    presetDisplay.setBounds(header);

    // 2. Main body padding
    auto body = area.reduced(14, 10);

    // Upper deck: OLED Visualizer + MeterBridge (200 px)
    auto upper = body.removeFromTop(200);
    meterBridge.setBounds(upper.removeFromRight(84));
    upper.removeFromRight(12);
    if (oledDisplay)
        oledDisplay->setBounds(upper);

    body.removeFromTop(12);

    // Lower deck: 4 balanced cards across 1032 px (304 + 240 + 228 + 224 + 3*12 = 1032)
    auto lower = body;
    modeLfoCardRect = lower.removeFromLeft(304);
    lower.removeFromLeft(12);
    modulationCardRect = lower.removeFromLeft(240);
    lower.removeFromLeft(12);
    analogToneCardRect = lower.removeFromLeft(228);
    lower.removeFromLeft(12);
    outputMixCardRect = lower;

    // --- Card 1: MODE & LFO ---
    {
        tzfBtn.setBounds(modeLfoCardRect.getRight() - 52, modeLfoCardRect.getY() + 7, 42, 18);
        harmTremBtn.setBounds(modeLfoCardRect.getRight() - 56, modeLfoCardRect.getY() + 7, 46, 18);
        barberpoleBtn.setBounds(modeLfoCardRect.getRight() - 74, modeLfoCardRect.getY() + 7, 64, 18);
        auto inner = modeLfoCardRect.reduced(10, 10);
        inner.removeFromTop(22); // Card title

        // Row 1: 5 Mode buttons
        auto modeRow = inner.removeFromTop(24);
        const int gap = 4;
        const int btnW = (modeRow.getWidth() - gap * (NMod::params::kModeCount - 1)) / NMod::params::kModeCount;
        for (int i = 0; i < NMod::params::kModeCount; ++i)
        {
            const int w = (i == NMod::params::kModeCount - 1) ? modeRow.getWidth() : btnW;
            modeBtns[static_cast<size_t>(i)].setBounds(modeRow.removeFromLeft(w));
            if (i < NMod::params::kModeCount - 1)
                modeRow.removeFromLeft(gap);
        }

        inner.removeFromTop(6);

        // Row 2: VOICES / STAGES / WAVE label + 4 selector buttons
        auto voiceRow = inner.removeFromTop(22);
        voicesLabelRect = voiceRow.removeFromLeft(62);
        voiceRow.removeFromLeft(6);
        const int vBtnW = (voiceRow.getWidth() - gap * (NMod::params::kVoicesCount - 1)) / NMod::params::kVoicesCount;
        for (int i = 0; i < NMod::params::kVoicesCount; ++i)
        {
            const int w = (i == NMod::params::kVoicesCount - 1) ? voiceRow.getWidth() : vBtnW;
            voicesBtns[static_cast<size_t>(i)].setBounds(voiceRow.removeFromLeft(w));
            if (i < NMod::params::kVoicesCount - 1)
                voiceRow.removeFromLeft(gap);
        }

        inner.removeFromTop(6);

        // Row 2.5: LFO SHAPE label + 3 selector buttons (SINE / TRI / DRIFT)
        auto shapeRow = inner.removeFromTop(22);
        lfoShapeLabelRect = shapeRow.removeFromLeft(62);
        shapeRow.removeFromLeft(6);
        const int sBtnW = (shapeRow.getWidth() - gap * (NMod::params::kLfoShapeCount - 1)) / NMod::params::kLfoShapeCount;
        for (int i = 0; i < NMod::params::kLfoShapeCount; ++i)
        {
            const int w = (i == NMod::params::kLfoShapeCount - 1) ? shapeRow.getWidth() : sBtnW;
            lfoShapeBtns[static_cast<size_t>(i)].setBounds(shapeRow.removeFromLeft(w));
            if (i < NMod::params::kLfoShapeCount - 1)
                shapeRow.removeFromLeft(gap);
        }

        inner.removeFromTop(8);

        // Row 3: RATE (or SYNC DIV) & SPREAD knobs
        const int halfW = inner.getWidth() / 2;
        auto leftSlot  = inner.removeFromLeft(halfW);
        auto rightSlot = inner;
        const int knobSz = 66;
        const auto rateRect = leftSlot.withSizeKeepingCentre(knobSz, knobSz);
        rateSlider.setBounds(rateRect);
        syncDivSlider.setBounds(rateRect);
        spreadSlider.setBounds(rightSlot.withSizeKeepingCentre(knobSz, knobSz));
    }

    // --- Card 2: MODULATION ---
    {
        envDuckBtn.setBounds(modulationCardRect.getRight() - 52, modulationCardRect.getY() + 7, 42, 18);
        extScBtn.setBounds(modulationCardRect.getRight() - 104, modulationCardRect.getY() + 7, 48, 18);
        auto inner = modulationCardRect.reduced(8, 10);
        inner.removeFromTop(24);
        const int slotW = inner.getWidth() / 3;
        const int knobSz = 60;
        depthSlider.setBounds(inner.removeFromLeft(slotW).withSizeKeepingCentre(knobSz, knobSz));
        feedbackSlider.setBounds(inner.removeFromLeft(slotW).withSizeKeepingCentre(knobSz, knobSz));
        envSlider.setBounds(inner.withSizeKeepingCentre(knobSz, knobSz));
    }

    // --- Card 3: ANALOG TONE ---
    {
        auto inner = analogToneCardRect.reduced(8, 10);
        inner.removeFromTop(24);
        const int slotW = inner.getWidth() / 3;
        const int knobSz = 60;
        centerFreqSlider.setBounds(inner.removeFromLeft(slotW).withSizeKeepingCentre(knobSz, knobSz));
        warmthSlider.setBounds(inner.removeFromLeft(slotW).withSizeKeepingCentre(knobSz, knobSz));
        hpfSlider.setBounds(inner.withSizeKeepingCentre(knobSz, knobSz));
    }

    // --- Card 4: OUTPUT & MIX ---
    {
        auto inner = outputMixCardRect.reduced(8, 10);
        inner.removeFromTop(24);
        const int slotW = inner.getWidth() / 3;
        const int knobSz = 60;
        widthSlider.setBounds(inner.removeFromLeft(slotW).withSizeKeepingCentre(knobSz, knobSz));
        mixSlider.setBounds(inner.removeFromLeft(slotW).withSizeKeepingCentre(knobSz, knobSz));
        outputSlider.setBounds(inner.withSizeKeepingCentre(knobSz, knobSz));
    }

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds());
}

void NModAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;

    // Deep obsidian chassis
    g.fillAll(kBgObsidian);

    // Header bar background & hairline divider
    g.setColour(kBgHeader);
    g.fillRect(0, 0, getWidth(), 50);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(50, 0.0f, static_cast<float>(getWidth()));

    // Brand badge
    drawBrandBadge(g, { 14, 6, 152, 38 }, "nMod", "MULTI-MODULATOR");

    // Module cards
    nbundle::drawCard(g, modeLfoCardRect,    "MODE & LFO",    kGold);
    nbundle::drawCard(g, modulationCardRect, "MODULATION",    kModAccent);
    nbundle::drawCard(g, analogToneCardRect, "ANALOG TONE",   kCoral);
    nbundle::drawCard(g, outputMixCardRect,  "OUTPUT & MIX",  kEmerald);

    auto& state = processor.getState();
    const int  modeIdx    = juce::jlimit(0, NMod::params::kModeCount - 1, nbundle::dsp::loadInt(state, NMod::params::mode, 0));
    const bool syncOn     = nbundle::dsp::loadBool(state, NMod::params::sync, false);
    const bool harmTremOn = nbundle::dsp::loadBool(state, NMod::params::harmonicTrem, false);

    // Dynamic Voices / Stages / Wave row label + LFO Shape row label
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    const juce::String rowTitle = (modeIdx == NMod::params::kModePhaser)  ? "STAGES"
                                : (modeIdx == NMod::params::kModeTremolo) ? "WAVE"
                                                                          : "VOICES";
    g.drawText(rowTitle, voicesLabelRect, juce::Justification::centredLeft);

    const int  barberpoleIdx = juce::jlimit(0, NMod::params::kBarberpoleCount - 1, nbundle::dsp::loadInt(state, NMod::params::barberpole, 0));
    const bool shapeDimmed   = (modeIdx == NMod::params::kModeTremolo)
                            || (modeIdx == NMod::params::kModePhaser && barberpoleIdx != NMod::params::kBarberpoleOff);
    g.setColour(shapeDimmed ? kTextMuted.withAlpha(0.4f) : kTextMuted);
    g.drawText("SHAPE", lfoShapeLabelRect, juce::Justification::centredLeft);

    // Card 1 knob readouts
    if (syncOn)
    {
        const int divIdx = juce::jlimit(0, 11, static_cast<int>(std::lround(syncDivSlider.getValue())));
        nbundle::drawKnobReadout(g, syncDivSlider, "SYNC DIV",
                                 nbundle::dsp::kSyncDivNames[static_cast<size_t>(divIdx)]);
    }
    else
    {
        nbundle::drawKnobReadout(g, rateSlider, "RATE", fmtRateHz(rateSlider.getValue()));
    }
    nbundle::drawKnobReadout(g, spreadSlider, "SPREAD", fmtDeg(spreadSlider.getValue()));

    // Card 2 knob readouts
    const bool envDuckOn = nbundle::dsp::loadBool(state, NMod::params::envInvert, false);
    nbundle::drawKnobReadout(g, depthSlider, "DEPTH", nbundle::fmtPct(depthSlider.getValue()));
    nbundle::drawKnobReadout(g, feedbackSlider,
                             (modeIdx == NMod::params::kModePhaser) ? "RESONANCE" : "FEEDBACK",
                             fmtSignedPct(feedbackSlider.getValue()));
    nbundle::drawKnobReadout(g, envSlider, envDuckOn ? "ENV DUCK" : "ENV", nbundle::fmtPct(envSlider.getValue()));

    // Card 3 knob readouts
    {
        const double manualNorm = std::clamp(centerFreqSlider.getValue() * 0.01, 0.0, 1.0);
        if (modeIdx == NMod::params::kModePhaser)
        {
            const double centerHz = 150.0 * std::pow(4056.0 / 150.0, manualNorm);
            nbundle::drawKnobReadout(g, centerFreqSlider, "CENTER", nbundle::fmtFreq(centerHz));
        }
        else if (modeIdx == NMod::params::kModeTremolo && harmTremOn)
        {
            const double xoverHz = 150.0 * std::pow(1200.0 / 150.0, manualNorm);
            nbundle::drawKnobReadout(g, centerFreqSlider, "XOVER", nbundle::fmtFreq(xoverHz));
        }
        else
        {
            nbundle::drawKnobReadout(g, centerFreqSlider, "MANUAL", nbundle::fmtPct(centerFreqSlider.getValue()));
        }
    }
    nbundle::drawKnobReadout(g, warmthSlider, "WARMTH", nbundle::fmtPct(warmthSlider.getValue()));
    nbundle::drawKnobReadout(g, hpfSlider, "SUB HPF",
                             hpfSlider.getValue() <= 21.0 ? "OFF" : nbundle::fmtFreq(hpfSlider.getValue()));

    // Card 4 knob readouts
    nbundle::drawKnobReadout(g, widthSlider,  "WIDTH",  nbundle::fmtPct(widthSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,    "MIX",    nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider, "OUTPUT", nbundle::fmtDb(outputSlider.getValue(), true));
}

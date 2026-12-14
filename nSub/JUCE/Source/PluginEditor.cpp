#include "PluginEditor.h"
#include "NBundleDsp.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1060;
constexpr int kBaseHeight = 540;
constexpr std::array<float, 4> kScaleFactors { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

juce::String fmtOddEven(double v)
{
    if (std::abs(v) < 3.0)
        return "BAL";
    if (v < 0.0)
        return "EVEN " + juce::String(static_cast<int>(std::round(-v))) + "%";
    return "ODD " + juce::String(static_cast<int>(std::round(v))) + "%";
}

juce::String fmtDeg(double deg)
{
    return juce::String(static_cast<int>(std::round(deg))) + juce::String::fromUTF8("\xc2\xb0");
}

juce::String fmtHarmShape(double v)
{
    if (std::abs(v) < 3.0)
        return "FLAT";
    if (v < 0.0)
        return "WARM " + juce::String(static_cast<int>(std::round(-v))) + "%";
    return "CUT " + juce::String(static_cast<int>(std::round(v))) + "%";
}

juce::String fmtSubLimit(double db)
{
    if (db >= -0.05)
        return "OFF";
    return juce::String(db, 1) + " dB";
}
} // namespace

//==============================================================================
// SubOledDisplay: Zoomed 20–400 Hz Low-End Spectrum + Sub/Harmonic Activity
//==============================================================================
SubOledDisplay::SubOledDisplay(NSubAudioProcessor& proc)
    : processor(proc)
{
    preDb.fill(-72.0f);
    postDb.fill(-72.0f);
}

float SubOledDisplay::freqToX(float hz, float left, float width) const noexcept
{
    const float clamped = std::clamp(hz, kMinFreq, kMaxFreq);
    const float norm = std::log(clamped / kMinFreq) / std::log(kMaxFreq / kMinFreq);
    return left + norm * width;
}

float SubOledDisplay::dbToY(float db, float top, float height) const noexcept
{
    const float norm = std::clamp((db + 66.0f) / 66.0f, 0.0f, 1.0f);
    return top + (1.0f - norm) * height;
}

void SubOledDisplay::computeSpectra()
{
    processor.getDsp().copySpectrumBuffers(preTime, postTime);
    const double sr = std::max(8000.0, processor.getActiveSampleRate());
    constexpr int N = NSub::Processor::kFftSize;
    const float binHz = static_cast<float>(sr / static_cast<double>(N));
    const float normFactor = 2.0f / static_cast<float>(N);

    auto runFft = [&](const std::array<float, N>& src, std::array<float, kSpecBins>& dst)
    {
        std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);
        for (int i = 0; i < N; ++i)
            fftBuf[static_cast<size_t>(i)] = src[static_cast<size_t>(i)];

        window.multiplyWithWindowingTable(fftBuf.data(), static_cast<size_t>(N));
        fft.performFrequencyOnlyForwardTransform(fftBuf.data());

        for (int b = 0; b < kSpecBins; ++b)
        {
            const float frac = static_cast<float>(b) / static_cast<float>(kSpecBins - 1);
            const float f = kMinFreq * std::pow(kMaxFreq / kMinFreq, frac);
            const float exactBin = f / binHz;
            const int i0 = std::clamp(static_cast<int>(std::floor(exactBin)), 1, N / 2 - 2);
            const int i1 = i0 + 1;
            const float t = exactBin - static_cast<float>(i0);

            // Cubic/linear magnitude interpolation for smooth zoomed 20-400 Hz curve
            const float m0 = fftBuf[static_cast<size_t>(i0)] * normFactor;
            const float m1 = fftBuf[static_cast<size_t>(i1)] * normFactor;
            const float mag = m0 + (m1 - m0) * t;
            const float db = std::max(-72.0f, 20.0f * std::log10(std::max(1.0e-5f, mag * 2.0f)));

            // Smooth attack/release ballistics
            const float prev = dst[static_cast<size_t>(b)];
            dst[static_cast<size_t>(b)] = (db > prev) ? (prev * 0.25f + db * 0.75f)
                                                      : (prev * 0.72f + db * 0.28f);
        }
    };

    runFft(preTime, preDb);
    runFft(postTime, postDb);
}

void SubOledDisplay::updateData(const NSub::MeterSnapshot& meters)
{
    snap = meters;
    smoothSubAct  = (meters.subActivity  > smoothSubAct)  ? (smoothSubAct  * 0.25f + meters.subActivity  * 0.75f)
                                                          : (smoothSubAct  * 0.80f + meters.subActivity  * 0.20f);
    smoothHarmAct = (meters.harmActivity > smoothHarmAct) ? (smoothHarmAct * 0.25f + meters.harmActivity * 0.75f)
                                                          : (smoothHarmAct * 0.80f + meters.harmActivity * 0.20f);
    smoothSubDb   = smoothSubDb  * 0.65f + meters.subDb  * 0.35f;
    smoothHarmDb  = smoothHarmDb * 0.65f + meters.harmDb * 0.35f;
    smoothPhaseCorr = smoothPhaseCorr * 0.70f + meters.phaseCorr * 0.30f;
    computeSpectra();
    repaint();
}

void SubOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    using namespace nbundle::dsp;

    const auto full = getLocalBounds().toFloat();
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(full, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(full.reduced(0.5f), 7.0f, 1.0f);

    auto& state = processor.getState();
    const bool bypassed  = loadBool(state, NSub::params::bypass, false);
    const float xoverHz  = loadFloat(state, NSub::params::xoverFreq, 80.0f);
    const float harmCut  = loadFloat(state, NSub::params::harmCutoff, 280.0f);
    const bool hpfOn     = loadBool(state, NSub::params::hpfOn, true);
    const float hpfHz    = loadFloat(state, NSub::params::hpfFreq, 28.0f);
    const bool subMono   = loadBool(state, NSub::params::subMono, true);
    const bool soloLow   = loadBool(state, NSub::params::soloLow, false);
    const bool deltaOn   = loadBool(state, NSub::params::delta, false);
    const bool autoOn    = loadBool(state, NSub::params::autoGain, false);
    const int subMode    = std::clamp(loadInt(state, NSub::params::subMode, 0), 0, 2);

    // Split OLED well into Spectrum Plot (left) + Activity Telemetry Panel (right)
    const float rightPanelW = 162.0f;
    const auto plotOuter = full.withTrimmedRight(rightPanelW + 6.0f).reduced(10.0f, 8.0f);
    const auto plot = juce::Rectangle<float>(plotOuter.getX() + 26.0f,
                                             plotOuter.getY() + 18.0f,
                                             plotOuter.getWidth() - 34.0f,
                                             plotOuter.getHeight() - 34.0f);

    // Top title & legend bar inside OLED
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("LOW-END SPECTRUM  (20 Hz - 400 Hz)",
               static_cast<int>(plot.getX()), static_cast<int>(plotOuter.getY()),
               240, 14, juce::Justification::centredLeft);

    // Legend: PRE (slate) vs POST (gold/coral)
    const float legX = plot.getRight() - 180.0f;
    const float legY = plotOuter.getY() + 3.0f;
    g.setColour(kTextMuted.withAlpha(0.7f));
    g.fillRoundedRectangle(legX, legY + 3.0f, 10.0f, 3.0f, 1.0f);
    g.setColour(kTextMuted);
    g.drawText("PRE", static_cast<int>(legX + 14.0f), static_cast<int>(plotOuter.getY()), 32, 14, juce::Justification::centredLeft);

    g.setColour(kCoral);
    g.fillRoundedRectangle(legX + 52.0f, legY + 3.0f, 10.0f, 3.0f, 1.0f);
    g.setColour(kCoral);
    g.drawText("SUB", static_cast<int>(legX + 66.0f), static_cast<int>(plotOuter.getY()), 32, 14, juce::Justification::centredLeft);

    g.setColour(kGold);
    g.fillRoundedRectangle(legX + 104.0f, legY + 3.0f, 10.0f, 3.0f, 1.0f);
    g.setColour(kGold);
    g.drawText("HARM", static_cast<int>(legX + 118.0f), static_cast<int>(plotOuter.getY()), 44, 14, juce::Justification::centredLeft);

    // Subtle recessed plot inner frame
    g.setColour(juce::Colour(0xff07090c));
    g.fillRoundedRectangle(plot, 4.0f);

    // Gridlines: horizontal dB lines
    g.setFont(juce::Font(juce::FontOptions(8.5f)));
    for (int db : { 0, -12, -24, -36, -48, -60 })
    {
        const float y = dbToY(static_cast<float>(db), plot.getY(), plot.getHeight());
        g.setColour(kCardBorder.withAlpha(db == -24 ? 0.55f : 0.32f));
        g.drawHorizontalLine(static_cast<int>(std::round(y)), plot.getX(), plot.getRight());
        g.setColour(kTextDim);
        g.drawText(juce::String(db), static_cast<int>(plotOuter.getX() - 2.0f),
                   static_cast<int>(y - 6.0f), 24, 12, juce::Justification::centredRight);
    }

    // Gridlines: vertical log frequency lines (20..400 Hz)
    constexpr std::array<float, 11> kFreqTicks { 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 80.0f, 100.0f, 150.0f, 200.0f, 300.0f, 400.0f };
    for (float f : kFreqTicks)
    {
        const float x = freqToX(f, plot.getX(), plot.getWidth());
        g.setColour(kCardBorder.withAlpha((f == 50.0f || f == 100.0f || f == 200.0f) ? 0.55f : 0.28f));
        g.drawVerticalLine(static_cast<int>(std::round(x)), plot.getY(), plot.getBottom());

        g.setColour(kTextDim);
        const juce::String lbl = (f == 400.0f) ? "400Hz" : juce::String(static_cast<int>(f));
        g.drawText(lbl, static_cast<int>(x - 18.0f), static_cast<int>(plot.getBottom() + 3.0f),
                   36, 12, juce::Justification::centred);
    }

    // Clip drawing to plot bounds for curves & zone shading
    {
        juce::Graphics::ScopedSaveState clipState(g);
        g.reduceClipRegion(plot.toNearestInt());

        const float xoverX = freqToX(xoverHz, plot.getX(), plot.getWidth());
        const float harmX  = freqToX(harmCut, plot.getX(), plot.getWidth());

        // Subtle zone tints: Sub zone (left of xover) & Harmonic zone (xover..harmCut)
        g.setColour(kCoral.withAlpha(0.055f));
        g.fillRect(plot.getX(), plot.getY(), xoverX - plot.getX(), plot.getHeight());

        g.setColour(kGold.withAlpha(0.045f));
        g.fillRect(xoverX, plot.getY(), std::max(0.0f, harmX - xoverX), plot.getHeight());

        // Sub-Sonic HPF cut shading
        if (hpfOn && !bypassed)
        {
            const float hpfX = freqToX(hpfHz, plot.getX(), plot.getWidth());
            g.setColour(kSky.withAlpha(0.09f));
            g.fillRect(plot.getX(), plot.getY(), std::max(0.0f, hpfX - plot.getX()), plot.getHeight());

            g.setColour(kSky.withAlpha(0.65f));
            const float dash[2] = { 3.0f, 3.0f };
            g.drawDashedLine({ hpfX, plot.getY(), hpfX, plot.getBottom() }, dash, 2, 1.1f);
        }

        // Build Pre and Post spectrum paths
        auto buildPath = [&](const std::array<float, kSpecBins>& bins, bool closed) -> juce::Path
        {
            juce::Path p;
            for (int b = 0; b < kSpecBins; ++b)
            {
                const float frac = static_cast<float>(b) / static_cast<float>(kSpecBins - 1);
                const float f = kMinFreq * std::pow(kMaxFreq / kMinFreq, frac);
                const float x = freqToX(f, plot.getX(), plot.getWidth());
                const float y = dbToY(bins[static_cast<size_t>(b)], plot.getY(), plot.getHeight());
                if (b == 0)
                    p.startNewSubPath(x, y);
                else
                    p.lineTo(x, y);
            }
            if (closed)
            {
                p.lineTo(plot.getRight(), plot.getBottom());
                p.lineTo(plot.getX(), plot.getBottom());
                p.closeSubPath();
            }
            return p;
        };

        // Draw Pre spectrum (muted slate)
        auto preFill = buildPath(preDb, true);
        g.setColour(kTextMuted.withAlpha(0.14f));
        g.fillPath(preFill);
        auto preLine = buildPath(preDb, false);
        g.setColour(kTextMuted.withAlpha(0.65f));
        g.strokePath(preLine, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Draw Post spectrum (coral below crossover, champagne gold above crossover)
        auto postFill = buildPath(postDb, true);
        auto postLine = buildPath(postDb, false);

        juce::ColourGradient postFillGrad(kCoral.withAlpha(bypassed ? 0.10f : 0.34f), plot.getX(), plot.getY(),
                                          kGold.withAlpha(bypassed ? 0.08f : 0.24f), plot.getRight(), plot.getBottom(), false);
        postFillGrad.addColour(std::clamp((xoverX - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.05f, 0.95f),
                               kGold.withAlpha(bypassed ? 0.09f : 0.30f));
        g.setGradientFill(postFillGrad);
        g.fillPath(postFill);

        juce::ColourGradient postLineGrad(bypassed ? kTextMuted : kCoral, plot.getX(), plot.getY(),
                                          bypassed ? kTextMuted : kGoldBright, plot.getRight(), plot.getY(), false);
        postLineGrad.addColour(std::clamp((xoverX - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.05f, 0.95f),
                               bypassed ? kTextMuted : kGold);
        g.setGradientFill(postLineGrad);
        g.strokePath(postLine, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Crossover vertical marker + pill tag
        {
            const float dash[2] = { 4.0f, 3.0f };
            g.setColour(kCoral.withAlpha(0.85f));
            g.drawDashedLine({ xoverX, plot.getY(), xoverX, plot.getBottom() }, dash, 2, 1.4f);

            const juce::String xTag = "XOVER " + nbundle::fmtFreq(xoverHz);
            const float tagW = 74.0f;
            const float tagX = std::clamp(xoverX - tagW * 0.5f, plot.getX() + 4.0f, plot.getRight() - tagW - 4.0f);
            const juce::Rectangle<float> pill(tagX, plot.getY() + 5.0f, tagW, 16.0f);
            g.setColour(kBgObsidian.withAlpha(0.88f));
            g.fillRoundedRectangle(pill, 3.5f);
            g.setColour(kCoral);
            g.drawRoundedRectangle(pill, 3.5f, 1.0f);
            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.drawText(xTag, pill.toNearestInt(), juce::Justification::centred);
        }

        // Harmonic ceiling vertical marker
        if (harmCut < 395.0f)
        {
            const float dash[2] = { 2.0f, 4.0f };
            g.setColour(kGold.withAlpha(0.45f));
            g.drawDashedLine({ harmX, plot.getY(), harmX, plot.getBottom() }, dash, 2, 1.0f);
        }

        // Mode overlay badge (SOLO / DELTA / BYPASS)
        if (bypassed || soloLow || deltaOn)
        {
            const juce::String badge = bypassed ? "BYPASSED" : (deltaOn ? "DELTA MONITOR" : "SOLO SUB + HARM");
            const juce::Colour col = bypassed ? kTextMuted : (deltaOn ? kAmber : kCoral);
            const juce::Rectangle<float> br(plot.getRight() - 108.0f, plot.getY() + 6.0f, 102.0f, 17.0f);
            g.setColour(kBgObsidian.withAlpha(0.90f));
            g.fillRoundedRectangle(br, 3.5f);
            g.setColour(col);
            g.drawRoundedRectangle(br, 3.5f, 1.0f);
            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.drawText(badge, br.toNearestInt(), juce::Justification::centred);
        }
    }

    // Crisp plot outline
    g.setColour(kCardBorder.withAlpha(0.7f));
    g.drawRoundedRectangle(plot, 4.0f, 1.0f);

    //==========================================================================
    // Right-Side Activity Telemetry Strip (SUB & HARMONICS LED meters + badges)
    //==========================================================================
    const auto side = juce::Rectangle<float>(full.getRight() - rightPanelW - 6.0f,
                                             full.getY() + 8.0f,
                                             rightPanelW,
                                             full.getHeight() - 16.0f);
    g.setColour(juce::Colour(0xff0f1218));
    g.fillRoundedRectangle(side, 5.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(side, 5.0f, 1.0f);

    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("ENGINE ACTIVITY", static_cast<int>(side.getX() + 8.0f), static_cast<int>(side.getY() + 6.0f),
               static_cast<int>(side.getWidth() - 16.0f), 14, juce::Justification::centredLeft);

    auto drawActivityMeter = [&](juce::Rectangle<float> area, const juce::String& title,
                                 float normVal, float dbVal, juce::Colour accent)
    {
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(accent);
        g.drawText(title, static_cast<int>(area.getX()), static_cast<int>(area.getY()),
                   static_cast<int>(area.getWidth() * 0.58f), 13, juce::Justification::centredLeft);

        g.setColour(kTextMain);
        const juce::String dbTxt = (dbVal <= -58.0f) ? "-inf" : (juce::String(dbVal, 1) + " dB");
        g.drawText(dbTxt, static_cast<int>(area.getX() + area.getWidth() * 0.52f), static_cast<int>(area.getY()),
                   static_cast<int>(area.getWidth() * 0.48f), 13, juce::Justification::centredRight);

        const auto bar = juce::Rectangle<float>(area.getX(), area.getY() + 16.0f, area.getWidth(), 14.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(bar, 3.0f);

        constexpr int segs = 16;
        const float gap = 2.0f;
        const float sw = (bar.getWidth() - 6.0f - gap * (segs - 1)) / static_cast<float>(segs);
        const int lit = static_cast<int>(std::round(std::clamp(normVal, 0.0f, 1.0f) * segs));
        for (int i = 0; i < segs; ++i)
        {
            const float sx = bar.getX() + 3.0f + static_cast<float>(i) * (sw + gap);
            g.setColour(i < lit ? accent : accent.withAlpha(0.12f));
            g.fillRoundedRectangle(sx, bar.getY() + 2.5f, sw, bar.getHeight() - 5.0f, 1.2f);
        }
    };

    const float padX = side.getX() + 10.0f;
    const float wIn  = side.getWidth() - 20.0f;
    const juce::String subModeTag = (subMode == 0) ? "SUB / DIV" : ((subMode == 1) ? "SUB / PLL" : "SUB / RES");
    drawActivityMeter({ padX, side.getY() + 24.0f, wIn, 32.0f }, subModeTag, bypassed ? 0.0f : smoothSubAct,
                      bypassed ? -60.0f : smoothSubDb, kCoral);
    drawActivityMeter({ padX, side.getY() + 62.0f, wIn, 32.0f }, "HARMONICS", bypassed ? 0.0f : smoothHarmAct,
                      bypassed ? -60.0f : smoothHarmDb, kGold);

    // Real-time Sub-to-Dry Phase Correlation Meter (-1.0 .. +1.0)
    {
        const float cy = side.getY() + 102.0f;
        const float corr = bypassed ? 0.0f : std::clamp(smoothPhaseCorr, -1.0f, 1.0f);
        const juce::Colour corrCol = (corr >= 0.20f) ? kEmerald : ((corr <= -0.15f) ? kCoral : kAmber);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("PHASE CORR", static_cast<int>(padX), static_cast<int>(cy),
                   static_cast<int>(wIn * 0.62f), 13, juce::Justification::centredLeft);

        g.setColour(bypassed ? kTextDim : corrCol.brighter(0.15f));
        const juce::String corrTxt = (corr >= 0.0f ? "+" : "") + juce::String(corr, 2);
        g.drawText(corrTxt, static_cast<int>(padX + wIn * 0.56f), static_cast<int>(cy),
                   static_cast<int>(wIn * 0.44f), 13, juce::Justification::centredRight);

        const auto bar = juce::Rectangle<float>(padX, cy + 16.0f, wIn, 14.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(bar, 3.0f);
        g.setColour(kCardBorder.withAlpha(0.6f));
        g.drawRoundedRectangle(bar, 3.0f, 0.8f);

        const float innerX = bar.getX() + 3.0f;
        const float innerW = bar.getWidth() - 6.0f;
        const float midX = innerX + innerW * 0.5f;
        const float fillW = std::abs(corr) * (innerW * 0.5f);
        if (fillW > 1.0f)
        {
            const float fx = (corr >= 0.0f) ? midX : (midX - fillW);
            g.setColour(corrCol.withAlpha(0.85f));
            g.fillRoundedRectangle(fx, bar.getY() + 2.5f, fillW, bar.getHeight() - 5.0f, 1.5f);
        }

        // Center 0 tick & -1 / +1 markers
        g.setColour(kTextMuted.withAlpha(0.75f));
        g.drawVerticalLine(static_cast<int>(std::round(midX)), bar.getY() + 1.5f, bar.getBottom() - 1.5f);

        g.setFont(juce::Font(juce::FontOptions(7.5f, juce::Font::bold)));
        g.setColour(kTextDim);
        g.drawText("-1", static_cast<int>(padX), static_cast<int>(bar.getBottom() + 1.0f), 16, 10, juce::Justification::centredLeft);
        g.drawText("0", static_cast<int>(midX - 8.0f), static_cast<int>(bar.getBottom() + 1.0f), 16, 10, juce::Justification::centred);
        g.drawText("+1", static_cast<int>(padX + wIn - 18.0f), static_cast<int>(bar.getBottom() + 1.0f), 18, 10, juce::Justification::centredRight);
    }

    // Status pills at bottom of telemetry strip
    auto drawStatusPill = [&](juce::Rectangle<float> r, const juce::String& label, bool active, juce::Colour col)
    {
        g.setColour(active ? col.withAlpha(0.16f) : kCtrlBg.withAlpha(0.55f));
        g.fillRoundedRectangle(r, 3.5f);
        g.setColour(active ? col.withAlpha(0.75f) : kCardBorder);
        g.drawRoundedRectangle(r, 3.5f, 0.9f);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(active ? col.brighter(0.2f) : kTextDim);
        g.drawText(label, r.toNearestInt(), juce::Justification::centred);
    };

    const float pillY = side.getY() + 150.0f;
    drawStatusPill({ padX, pillY, wIn, 20.0f },
                   subMono ? ("SUB MONO < " + nbundle::fmtFreq(xoverHz)) : "SUB STEREO",
                   subMono && !bypassed, kSky);
    drawStatusPill({ padX, pillY + 24.0f, wIn, 20.0f },
                   hpfOn ? ("HPF 24dB @ " + nbundle::fmtFreq(hpfHz)) : "HPF OFF",
                   hpfOn && !bypassed, kCyan);

    const juce::String agText = autoOn ? ("AUTO " + nbundle::fmtDb(snap.autoGainDb)) : "AUTO-GAIN OFF";
    drawStatusPill({ padX, pillY + 48.0f, wIn, 20.0f }, agText, autoOn && !bypassed, kEmerald);
}

//==============================================================================
// NSubAudioProcessorEditor
//==============================================================================
NSubAudioProcessorEditor::NSubAudioProcessorEditor(NSubAudioProcessor& p)
    : AudioProcessorEditor(&p)
    , processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header Controls
    powerBtn.setClickingTogglesState(true);
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    powerBtn.setToggleState(!nbundle::dsp::loadBool(apvts, NSub::params::bypass, false), juce::dontSendNotification);
    powerBtn.onClick = [this]
    {
        nbundle::dsp::setParamPlain(processor.getState(), NSub::params::bypass, powerBtn.getToggleState() ? 0.0f : 1.0f);
        refreshControlStates();
    };
    addAndMakeVisible(powerBtn);

    prevPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() - 1 + n) % n);
            currentUserPresetPath.clear();
            updatePresetDisplay();
            refreshControlStates();
        }
    };
    addAndMakeVisible(prevPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    nextPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        if (n > 0)
        {
            processor.setCurrentProgram((processor.getCurrentProgram() + 1) % n);
            currentUserPresetPath.clear();
            updatePresetDisplay();
            refreshControlStates();
        }
    };
    addAndMakeVisible(nextPresetBtn);

    savePresetBtn.getProperties().set("accent", "eab354");
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.setClickingTogglesState(false);
    slotABtn.getProperties().set("accent", "eab354");
    slotABtn.getProperties().set("solidOn", true);
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    addAndMakeVisible(slotABtn);

    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(copyABBtn);

    slotBBtn.setClickingTogglesState(false);
    slotBBtn.getProperties().set("accent", "eab354");
    slotBBtn.getProperties().set("solidOn", true);
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    soloBtn.getProperties().set("accent", "e87b4a");
    soloBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(soloBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(apvts, NSub::params::soloLow, soloBtn));

    deltaBtn.getProperties().set("accent", "f0a038");
    deltaBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(deltaBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(apvts, NSub::params::delta, deltaBtn));

    autoGainBtn.getProperties().set("accent", "42c288");
    addAndMakeVisible(autoGainBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(apvts, NSub::params::autoGain, autoGainBtn));

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<SubOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Lower Deck: SUB GENERATOR
    auto addKnob = [&](juce::Slider& s, const char* paramId, const juce::String& accentHex, bool bipolar, double defVal)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        addAndMakeVisible(s);
        sliderAttachments.push_back(std::make_unique<SliderAttachment>(apvts, paramId, s));
    };

    auto setupModeBtn = [&](juce::TextButton& btn, int modeIdx)
    {
        btn.setClickingTogglesState(false);
        btn.getProperties().set("accent", "e87b4a");
        btn.getProperties().set("solidOn", true);
        btn.onClick = [this, modeIdx]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NSub::params::subMode, static_cast<float>(modeIdx));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    };
    setupModeBtn(subModeDividerBtn, 0);
    setupModeBtn(subModePllBtn,     1);
    setupModeBtn(subModeResoBtn,    2);

    addKnob(xoverSlider,    NSub::params::xoverFreq,  "e87b4a", false, 80.0);
    addKnob(subLevelSlider, NSub::params::subLevel,   "e87b4a", false, 40.0);
    addKnob(subLpSlider,    NSub::params::subLp,      "e87b4a", false, 72.0);
    addKnob(subPhaseSlider, NSub::params::subPhase,   "e87b4a", false, 0.0);

    autoPhaseBtn.setClickingTogglesState(false);
    autoPhaseBtn.getProperties().set("accent", "eab354");
    autoPhaseBtn.onClick = [this]
    {
        const auto m = processor.getDsp().getMeterSnapshot();
        const float optDeg = std::round(std::clamp(m.optimalPhaseDeg, 0.0f, 360.0f));
        nbundle::dsp::setParamPlain(processor.getState(), NSub::params::subPhase, optDeg);
        refreshControlStates();
    };
    addAndMakeVisible(autoPhaseBtn);

    // Lower Deck: PSYCHOACOUSTIC HARMONICS
    addKnob(harmonicsSlider,  NSub::params::harmonics,  "eab354", false, 45.0);
    addKnob(oddEvenSlider,    NSub::params::oddEven,    "eab354", true,  -20.0);
    addKnob(harmCutoffSlider, NSub::params::harmCutoff, "eab354", false, 280.0);
    addKnob(harmShapeSlider,  NSub::params::harmShape,  "eab354", true,  0.0);

    // Lower Deck: LOW-END CONTROL
    addKnob(punchSlider,    NSub::params::punch,    "4ea8e8", false, 30.0);
    addKnob(subTightSlider, NSub::params::subTight, "4ea8e8", false, 0.0);
    addKnob(origBassSlider, NSub::params::origBass, "eab354", false, 0.0);
    addKnob(hpfFreqSlider,  NSub::params::hpfFreq,  "42b8d4", false, 28.0);

    subMonoBtn.getProperties().set("accent", "4ea8e8");
    addAndMakeVisible(subMonoBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(apvts, NSub::params::subMono, subMonoBtn));

    hpfOnBtn.getProperties().set("accent", "42b8d4");
    addAndMakeVisible(hpfOnBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(apvts, NSub::params::hpfOn, hpfOnBtn));

    // Lower Deck: OUTPUT & MIX
    addKnob(mixSlider,      NSub::params::mix,      "42c288", false, 100.0);
    addKnob(outputSlider,   NSub::params::output,   "42c288", true,  0.0);
    addKnob(subLimitSlider, NSub::params::subLimit, "e87b4a", false, 0.0);

    // Overlay PresetBrowser (added last so it renders above all controls)
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nSub";
    adapter.filePatterns = "*.xml";
    adapter.listPresets = []() -> std::vector<nbundle::PresetEntry>
    {
        std::vector<nbundle::PresetEntry> out;
        for (size_t i = 0; i < NSub::presets::kFactoryPresets.size(); ++i)
        {
            const auto& fp = NSub::presets::kFactoryPresets[i];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(static_cast<int>(i));
            e.name = fp.name;
            e.category = fp.category;
            e.isUser = false;
            e.factoryIndex = static_cast<int>(i);
            out.push_back(e);
        }
        const auto dir = getUserPresetDir();
        if (dir.isDirectory())
        {
            for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.xml"))
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                e.name = f.getFileNameWithoutExtension();
                e.category = nbundle::PresetBrowser::kUserCategory;
                e.isUser = true;
                e.file = f;
                out.push_back(e);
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
                return true;
            }
            statusOut = "Failed to load user preset.";
            return false;
        }
        processor.setCurrentProgram(e.factoryIndex);
        currentUserPresetPath.clear();
        statusOut = "Loaded: " + e.name;
        return true;
    };
    adapter.onSaveAs = [this] { savePresetDialog(); };
    adapter.onInit = [this]
    {
        processor.setCurrentProgram(0);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
    };
    adapter.importPreset = [this](const juce::File& file, juce::String& statusOut) -> bool
    {
        if (processor.loadPresetFromFile(file))
        {
            currentUserPresetPath = file.getFullPathName();
            statusOut = "Imported: " + file.getFileNameWithoutExtension();
            return true;
        }
        statusOut = "Invalid preset XML.";
        return false;
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this]
    {
        updatePresetDisplay();
        refreshControlStates();
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    updatePresetDisplay();
    refreshControlStates();

    const float savedScale = nbundle::loadSavedUiScale("nSub", 1.0f);
    setSize(kBaseWidth, kBaseHeight);
    applyUiScale(nbundle::nearestScaleIndex(savedScale, kScaleFactors), false);
    startTimerHz(30);
}

NSubAudioProcessorEditor::~NSubAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NSubAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nSub")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NSubAudioProcessorEditor::savePresetDialog()
{
    auto dir = getUserPresetDir();
    fileChooser = std::make_unique<juce::FileChooser>("Save nSub Preset", dir.getChildFile("My Sub Preset.xml"), "*.xml");
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc)
                             {
                                 auto file = fc.getResult();
                                 if (file != juce::File())
                                 {
                                     if (!file.hasFileExtension(".xml"))
                                         file = file.withFileExtension(".xml");
                                     if (processor.savePresetToFile(file))
                                     {
                                         currentUserPresetPath = file.getFullPathName();
                                         if (presetBrowser)
                                             presetBrowser->refresh();
                                         updatePresetDisplay();
                                     }
                                 }
                             });
}

void NSubAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    juce::String detail;
    if (!isUser)
    {
        const int idx = processor.getCurrentProgram();
        if (idx >= 0 && idx < static_cast<int>(NSub::presets::kFactoryPresets.size()))
            detail = NSub::presets::kFactoryPresets[static_cast<size_t>(idx)].category;
    }
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             detail,
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NSubAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const bool bypassed = nbundle::dsp::loadBool(apvts, NSub::params::bypass, false);
    powerBtn.setToggleState(!bypassed, juce::dontSendNotification);

    const bool hpfEnabled = nbundle::dsp::loadBool(apvts, NSub::params::hpfOn, true);
    hpfFreqSlider.setEnabled(hpfEnabled && !bypassed);

    const int subMode = std::clamp(nbundle::dsp::loadInt(apvts, NSub::params::subMode, 0), 0, 2);
    subModeDividerBtn.setToggleState(subMode == 0, juce::dontSendNotification);
    subModePllBtn.setToggleState(subMode == 1, juce::dontSendNotification);
    subModeResoBtn.setToggleState(subMode == 2, juce::dontSendNotification);
    autoPhaseBtn.setEnabled(!bypassed);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    copyABBtn.setButtonText(processor.isSlotBActive() ? "<" : ">");

    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
    repaint();
}

void NSubAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    const float sc = kScaleFactors[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    setScaleFactor(sc);
    if (persist)
        nbundle::saveUiScale("nSub", sc);
}

void NSubAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    const bool subLimOn = nbundle::dsp::loadFloat(processor.getState(), NSub::params::subLimit, 0.0f) < -0.05f;
    meterBridge.setLevels(currentMeters.inDbL, currentMeters.inDbR,
                          currentMeters.outDbL, currentMeters.outDbR,
                          currentMeters.subLimGrDb, subLimOn);
    refreshControlStates();
}

void NSubAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;

    g.fillAll(kBgObsidian);

    // Top Header Bar background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseWidth, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseWidth));

    // Brand Badge
    drawBrandBadge(g, { 14, 4, 150, 40 }, "nSub", "SUB-BASS ENHANCER");

    // Lower Deck Cards
    nbundle::drawCard(g, subCardRect,     "SUB GENERATOR",            kCoral);
    nbundle::drawCard(g, harmCardRect,    "PSYCHOACOUSTIC HARMONICS", kGold);
    nbundle::drawCard(g, controlCardRect, "LOW-END CONTROL",          kSky);
    nbundle::drawCard(g, outputCardRect,  "OUTPUT & MIX",             kEmerald);

    // Knob labels & formatted value readouts
    const int subMode = std::clamp(nbundle::dsp::loadInt(processor.getState(), NSub::params::subMode, 0), 0, 2);
    nbundle::drawKnobReadout(g, xoverSlider,      "XOVER",     nbundle::fmtFreq(xoverSlider.getValue()));
    nbundle::drawKnobReadout(g, subLevelSlider,   "SUB LEVEL", nbundle::fmtPct(subLevelSlider.getValue()));
    nbundle::drawKnobReadout(g, subLpSlider,      subMode == 2 ? "RES FREQ" : "SUB LP", nbundle::fmtFreq(subLpSlider.getValue()));
    nbundle::drawKnobReadout(g, subPhaseSlider,   "PHASE",     fmtDeg(subPhaseSlider.getValue()));

    nbundle::drawKnobReadout(g, harmonicsSlider,  "HARMONICS",  nbundle::fmtPct(harmonicsSlider.getValue()));
    nbundle::drawKnobReadout(g, oddEvenSlider,    "ODD / EVEN", fmtOddEven(oddEvenSlider.getValue()));
    nbundle::drawKnobReadout(g, harmCutoffSlider, "CEILING",    nbundle::fmtFreq(harmCutoffSlider.getValue()));
    nbundle::drawKnobReadout(g, harmShapeSlider,  "ORDER TILT", fmtHarmShape(harmShapeSlider.getValue()));

    nbundle::drawKnobReadout(g, punchSlider,      "PUNCH",      nbundle::fmtPct(punchSlider.getValue()));
    nbundle::drawKnobReadout(g, subTightSlider,   "SUB TIGHT",  nbundle::fmtPct(subTightSlider.getValue()));
    nbundle::drawKnobReadout(g, origBassSlider,   "ORIG BASS",  nbundle::fmtDb(origBassSlider.getValue()));
    nbundle::drawKnobReadout(g, hpfFreqSlider,    "HPF FREQ",   nbundle::fmtFreq(hpfFreqSlider.getValue()));

    nbundle::drawKnobReadout(g, mixSlider,        "MIX",        nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider,     "OUTPUT",     nbundle::fmtDb(outputSlider.getValue()));
    nbundle::drawKnobReadout(g, subLimitSlider,   "SUB LIMIT",  fmtSubLimit(subLimitSlider.getValue()));
}

void NSubAudioProcessorEditor::resized()
{
    // Top Header Bar (y = 10, h = 28)
    int x = 166;
    const int hy = 10;
    const int hh = 28;

    powerBtn.setBounds(x, hy, 28, hh);           x += 36;
    prevPresetBtn.setBounds(x, hy, 24, hh);      x += 26;
    presetDisplay.setBounds(x, hy, 250, hh);     x += 252;
    nextPresetBtn.setBounds(x, hy, 24, hh);      x += 28;
    savePresetBtn.setBounds(x, hy, 44, hh);      x += 54;

    slotABtn.setBounds(x, hy, 24, hh);           x += 26;
    copyABBtn.setBounds(x, hy, 22, hh);          x += 24;
    slotBBtn.setBounds(x, hy, 24, hh);           x += 34;

    undoBtn.setBounds(x, hy, 44, hh);            x += 46;
    redoBtn.setBounds(x, hy, 44, hh);            x += 54;

    soloBtn.setBounds(x, hy, 46, hh);            x += 50;
    deltaBtn.setBounds(x, hy, 50, hh);           x += 54;
    autoGainBtn.setBounds(x, hy, 46, hh);        x += 54;
    scaleBtn.setBounds(kBaseWidth - 56, hy, 44, hh);

    // Upper Deck (y = 58, h = 256)
    const int pad = 12;
    const int upperY = 58;
    const int upperH = 256;
    const int meterW = 76;
    const int gap = 10;

    if (oledDisplay)
        oledDisplay->setBounds(pad, upperY, kBaseWidth - pad * 2 - meterW - gap, upperH);
    meterBridge.setBounds(kBaseWidth - pad - meterW, upperY, meterW, upperH);

    // Lower Deck (y = 324, h = 204)
    const int lowerY = upperY + upperH + 10;
    const int lowerH = kBaseHeight - lowerY - 12;
    const int w1 = 294;
    const int w2 = 250;
    const int w3 = 294;
    const int w4 = kBaseWidth - pad * 2 - w1 - w2 - w3 - gap * 3;

    subCardRect     = { pad,                                lowerY, w1, lowerH };
    harmCardRect    = { subCardRect.getRight() + gap,       lowerY, w2, lowerH };
    controlCardRect = { harmCardRect.getRight() + gap,      lowerY, w3, lowerH };
    outputCardRect  = { controlCardRect.getRight() + gap,   lowerY, w4, lowerH };

    auto placeRow = [&](const juce::Rectangle<int>& card, std::initializer_list<juce::Slider*> sliders, int yPos, int size)
    {
        const int count = static_cast<int>(sliders.size());
        const int colW = card.getWidth() / count;
        int idx = 0;
        for (auto* s : sliders)
        {
            const int cx = card.getX() + colW * idx + colW / 2;
            s->setBounds(cx - size / 2, yPos, size, size);
            ++idx;
        }
    };

    // Sub Generator: 3-mode selector bar + 3 primary knobs + PHASE knob & AUTO PHASE align button
    const int modeY = lowerY + 26;
    const int modeH = 18;
    const int modeGap = 4;
    const int modeW = (subCardRect.getWidth() - 20 - modeGap * 2) / 3;
    subModeDividerBtn.setBounds(subCardRect.getX() + 10,                        modeY, modeW, modeH);
    subModePllBtn.setBounds    (subCardRect.getX() + 10 + modeW + modeGap,      modeY, modeW, modeH);
    subModeResoBtn.setBounds   (subCardRect.getX() + 10 + (modeW + modeGap) * 2, modeY, modeW, modeH);

    const int subKnobSize = 50;
    const int subKnobY = lowerY + 60;
    placeRow(subCardRect, { &xoverSlider, &subLevelSlider, &subLpSlider }, subKnobY, subKnobSize);

    const int phaseKnobSize = 42;
    const int phaseKnobY = lowerY + 143;
    const int autoBtnW = 96;
    const int pairGap = 16;
    const int pairLeft = subCardRect.getCentreX() - (phaseKnobSize + pairGap + autoBtnW) / 2;
    subPhaseSlider.setBounds(pairLeft, phaseKnobY, phaseKnobSize, phaseKnobSize);
    autoPhaseBtn.setBounds(pairLeft + phaseKnobSize + pairGap, phaseKnobY + 9, autoBtnW, 24);

    const int harmKnobSize = 48;
    const int row1Y = lowerY + 46;
    const int row2Y = lowerY + 132;
    placeRow(harmCardRect, { &harmonicsSlider, &oddEvenSlider }, row1Y, harmKnobSize);
    placeRow(harmCardRect, { &harmCutoffSlider, &harmShapeSlider }, row2Y, harmKnobSize);

    // Low-End Control: 4 knobs on upper row + 2 crisp toggle pills below
    const int ctrlKnobSize = 54;
    const int ctrlKnobY = lowerY + 62;
    placeRow(controlCardRect, { &punchSlider, &subTightSlider, &origBassSlider, &hpfFreqSlider }, ctrlKnobY, ctrlKnobSize);
    const int pillW = (controlCardRect.getWidth() - 30) / 2;
    const int pillY = lowerY + lowerH - 36;
    subMonoBtn.setBounds(controlCardRect.getX() + 10, pillY, pillW, 24);
    hpfOnBtn.setBounds(controlCardRect.getX() + 20 + pillW, pillY, pillW, 24);

    // Output & Mix: 2 knobs on upper row + SUB LIMIT ceiling centered below
    placeRow(outputCardRect, { &mixSlider, &outputSlider }, row1Y, harmKnobSize);
    subLimitSlider.setBounds(outputCardRect.getCentreX() - harmKnobSize / 2, row2Y, harmKnobSize, harmKnobSize);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseWidth, kBaseHeight);
}

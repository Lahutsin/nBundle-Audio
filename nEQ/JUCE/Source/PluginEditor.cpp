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
// EqOledDisplay — Interactive Mastering EQ Curve + Live RTA + Dynamic Curve
// ============================================================================
EqOledDisplay::EqOledDisplay(NEQAudioProcessor& proc, std::function<int()> getEditPathFn)
    : processor(proc), getEditPath(std::move(getEditPathFn))
{
    preSpectrumDb.fill(-90.0f);
    postSpectrumDb.fill(-90.0f);
    collisionData.fill(0.0f);
    setTooltip("Double-click empty plot to add up to 16 precision bands (20 total); drag nodes for Freq/Gain; wheel=Q (Alt+wheel=Dyn); right-click for shape/M-S/delete");
}

EqOledDisplay::~EqOledDisplay()
{
    if (draggedFreqParam != nullptr)
    {
        draggedFreqParam->endChangeGesture();
        draggedFreqParam = nullptr;
    }
    if (draggedGainParam != nullptr)
    {
        draggedGainParam->endChangeGesture();
        draggedGainParam = nullptr;
    }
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

    if (showHub)
    {
        cachedInstances = processor.getDsp().getActiveInstances();
        processor.getDsp().computeCollisions(collisionData, hubCompareSlot);
    }

    repaint();
}

double EqOledDisplay::computeExtraBandsMagDb(double freqHz, double sr) const noexcept
{
    double totalDb = 0.0;
    const double fs = std::max(8000.0, sr);
    const double w = 2.0 * juce::MathConstants<double>::pi * freqHz / fs;
    const double cosW = std::cos(w);
    const double sinW = std::sin(w);
    const double cos2W = std::cos(2.0 * w);
    const double sin2W = std::sin(2.0 * w);

    for (int i = 0; i < NEQ::kExtraBandCount; ++i)
    {
        const auto eb = processor.getDsp().getExtraBand(i);
        if (!eb.enabled)
            continue;
        if (eb.type == NEQ::ExtraBandType::AllPass)
            continue;

        const double fc = std::clamp(static_cast<double>(eb.freqHz), 20.0, fs * 0.45);
        const double q  = std::clamp(static_cast<double>(eb.q), 0.2, 16.0);
        const double g  = std::clamp(static_cast<double>(eb.gainDb), -18.0, 18.0);
        if (eb.type == NEQ::ExtraBandType::Tilt)
        {
            const double oct = std::log2(std::max(10.0, freqHz) / fc);
            totalDb += std::clamp(g * std::tanh(oct * 0.45), -18.0, 18.0);
            continue;
        }
        if ((eb.type == NEQ::ExtraBandType::Bell || eb.type == NEQ::ExtraBandType::LowShelf || eb.type == NEQ::ExtraBandType::HighShelf)
            && std::abs(g) < 0.02)
            continue;

        const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / fs;
        const double cw0 = std::cos(w0);
        const double sw0 = std::sin(w0);
        const double alpha = sw0 / (2.0 * q);
        const double A = std::pow(10.0, g / 40.0);

        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0;
        switch (eb.type)
        {
            case NEQ::ExtraBandType::Bell:
                b0 = 1.0 + alpha * A; b1 = -2.0 * cw0; b2 = 1.0 - alpha * A;
                a0 = 1.0 + alpha / A; a1 = -2.0 * cw0; a2 = 1.0 - alpha / A;
                break;
            case NEQ::ExtraBandType::LowShelf:
            {
                const double sq = 2.0 * std::sqrt(A) * alpha;
                b0 = A * ((A + 1.0) - (A - 1.0) * cw0 + sq);
                b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw0);
                b2 = A * ((A + 1.0) - (A - 1.0) * cw0 - sq);
                a0 = (A + 1.0) + (A - 1.0) * cw0 + sq;
                a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw0);
                a2 = (A + 1.0) + (A - 1.0) * cw0 - sq;
                break;
            }
            case NEQ::ExtraBandType::HighShelf:
            {
                const double sq = 2.0 * std::sqrt(A) * alpha;
                b0 = A * ((A + 1.0) + (A - 1.0) * cw0 + sq);
                b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw0);
                b2 = A * ((A + 1.0) + (A - 1.0) * cw0 - sq);
                a0 = (A + 1.0) - (A - 1.0) * cw0 + sq;
                a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw0);
                a2 = (A + 1.0) - (A - 1.0) * cw0 - sq;
                break;
            }
            case NEQ::ExtraBandType::Notch:
                b0 = 1.0; b1 = -2.0 * cw0; b2 = 1.0;
                a0 = 1.0 + alpha; a1 = -2.0 * cw0; a2 = 1.0 - alpha;
                break;
            case NEQ::ExtraBandType::BandPass:
                b0 = alpha; b1 = 0.0; b2 = -alpha;
                a0 = 1.0 + alpha; a1 = -2.0 * cw0; a2 = 1.0 - alpha;
                break;
            default: break;
        }
        const double numRe = (b0 + b1 * cosW + b2 * cos2W) / a0;
        const double numIm = -(b1 * sinW + b2 * sin2W) / a0;
        const double denRe = 1.0 + (a1 * cosW + a2 * cos2W) / a0;
        const double denIm = -(a1 * sinW + a2 * sin2W) / a0;
        const double mag2 = (numRe * numRe + numIm * numIm) / std::max(1.0e-18, denRe * denRe + denIm * denIm);
        totalDb += 10.0 * std::log10(std::max(1.0e-12, mag2));
    }
    return totalDb;
}

void EqOledDisplay::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    nbundle::theme::drawOledFrame(g, bounds, kGold, 7.0f);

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

    // Spectral Dynamics Active Frequency Band Glow
    if (params.spectralDynDepthDb > 0.05f)
    {
        const float xLo = freqToX(params.spectralDynLowHz, plot);
        const float xHi = freqToX(params.spectralDynHighHz, plot);
        const float alpha = juce::jlimit(0.06f, 0.22f, (params.spectralDynDepthDb / 18.0f) * 0.20f);
        g.setColour(nbundle::theme::kCyan.withAlpha(alpha));
        g.fillRect(xLo, plot.getY(), std::max(2.0f, xHi - xLo), plot.getHeight());
        g.setColour(nbundle::theme::kCyan.withAlpha(0.65f));
        g.drawVerticalLine(juce::roundToInt(xLo), plot.getY(), plot.getBottom());
        g.drawVerticalLine(juce::roundToInt(xHi), plot.getY(), plot.getBottom());
    }

    // Cross-Instance Collision Heatmap Curtains (from NEQ::InstanceHub)
    if (showHub)
    {
        for (int b = 0; b < NEQ::kHubSpecBands; ++b)
        {
            const float coll = collisionData[static_cast<size_t>(b)];
            if (coll < 0.08f) continue;
            const float t0 = static_cast<float>(b) / static_cast<float>(NEQ::kHubSpecBands);
            const float t1 = static_cast<float>(b + 1) / static_cast<float>(NEQ::kHubSpecBands);
            const float f0 = 25.0f * std::pow(18000.0f / 25.0f, t0);
            const float f1 = 25.0f * std::pow(18000.0f / 25.0f, t1);
            const float x0 = freqToX(f0, plot);
            const float x1 = freqToX(f1, plot);
            g.setColour(nbundle::theme::kRedAlert.withAlpha(std::clamp(coll * 0.36f, 0.05f, 0.42f)));
            g.fillRect(x0, plot.getY(), std::max(2.0f, x1 - x0), plot.getHeight());
        }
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
        const double x = static_cast<double>(plot.getX() + static_cast<float>(px));
        const double f = static_cast<double>(xToFreq(static_cast<float>(x), plot));
        const double extraDb = computeExtraBandsMagDb(f, fs);
        const double staticDb = NEQ::Processor::computePathMagnitudeDb(activePath, params.eqModel, f, fs, nullptr) + extraDb;
        const double dynDb = NEQ::Processor::computePathMagnitudeDb(activePath, params.eqModel, f, fs, &activeDyn) + extraDb;

        const float yS = dbToY(static_cast<float>(staticDb), plot);
        const float yD = dbToY(static_cast<float>(dynDb), plot);

        if (px == 0)
        {
            staticCurve.startNewSubPath(static_cast<float>(x), yS);
            dynamicCurve.startNewSubPath(static_cast<float>(x), yD);
            fillArea.startNewSubPath(static_cast<float>(x), zeroY);
            fillArea.lineTo(static_cast<float>(x), yD);
        }
        else
        {
            staticCurve.lineTo(static_cast<float>(x), yS);
            dynamicCurve.lineTo(static_cast<float>(x), yD);
            fillArea.lineTo(static_cast<float>(x), yD);
        }
    }

    fillArea.lineTo(plot.getRight(), zeroY);
    fillArea.closeSubPath();
    g.setColour(curveColour.withAlpha(0.10f));
    g.fillPath(fillArea);

    // Static reference curve (subtle dashed-like lower opacity if dynamic modulation active)
    g.setColour(curveColour.withAlpha(0.45f));
    g.strokePath(staticCurve, juce::PathStrokeType(1.3f));

    // Live Dynamic EQ curve (bright crisp glowing trace)
    nbundle::theme::drawGlowingPath(g, dynamicCurve, curveColour, 2.2f, 0.22f);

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

    // Extra Precision Bands (Bands 5..20) interactive nodes
    for (int ebIdx = 0; ebIdx < NEQ::kExtraBandCount; ++ebIdx)
    {
        const auto eb = processor.getDsp().getExtraBand(ebIdx);
        if (!eb.enabled)
            continue;
        const int globalIdx = NEQ::params::bandCount + ebIdx;
        const float x = freqToX(eb.freqHz, plot);
        const float y = dbToY(eb.gainDb, plot);
        const auto col = nbundle::theme::kCyan;
        const float r = (draggedBand == globalIdx) ? 7.5f : 6.0f;

        g.setColour(col.withAlpha(0.24f));
        g.fillEllipse(x - r - 2.5f, y - r - 2.5f, (r + 2.5f) * 2.0f, (r + 2.5f) * 2.0f);
        g.setColour(kBgOled);
        g.fillEllipse(x - r, y - r, r * 2.0f, r * 2.0f);
        g.setColour(col);
        g.drawEllipse(x - r, y - r, r * 2.0f, r * 2.0f, 1.8f);
        g.setFont(juce::FontOptions(7.5f, juce::Font::bold));
        g.drawText(juce::String(globalIdx + 1), juce::roundToInt(x - r), juce::roundToInt(y - r),
                   juce::roundToInt(r * 2.0f), juce::roundToInt(r * 2.0f), juce::Justification::centred);
    }

    // Cross-Instance Hub Floating List (top-left inside plot when HUB active)
    if (showHub)
    {
        const int rows = std::max(1, std::min(6, static_cast<int>(cachedInstances.size())));
        auto hubBox = juce::Rectangle<float>(plot.getX() + 6.0f, plot.getY() + 6.0f, 198.0f, 22.0f + rows * 16.0f);
        g.setColour(juce::Colour::fromRGBA(12, 15, 22, 232));
        g.fillRoundedRectangle(hubBox, 5.0f);
        g.setColour(nbundle::theme::kRedAlert.withAlpha(0.65f));
        g.drawRoundedRectangle(hubBox, 5.0f, 1.0f);

        g.setFont(nbundle::theme::makeUiFont(9.0f, true));
        g.setColour(kGold);
        g.drawText("INSTANCE HUB (" + juce::String(static_cast<int>(cachedInstances.size())) + " ACTIVE)",
                   hubBox.toNearestInt().reduced(8, 4).removeFromTop(14), juce::Justification::centredLeft);

        const int selfId = processor.getDsp().getInstanceSlotId();
        for (int i = 0; i < std::min(6, static_cast<int>(cachedInstances.size())); ++i)
        {
            const auto& inst = cachedInstances[static_cast<size_t>(i)];
            auto rowR = juce::Rectangle<int>(juce::roundToInt(hubBox.getX() + 8.0f),
                                             juce::roundToInt(hubBox.getY() + 20.0f) + i * 16,
                                             182, 14);
            const bool isSelf = (inst.slotId == selfId);
            g.setFont(nbundle::theme::makeMonoFont(9.0f, isSelf));
            g.setColour(isSelf ? nbundle::theme::kGoldBright : (inst.slotId == hubCompareSlot ? nbundle::theme::kRedAlert : kTextPrimary));
            g.drawFittedText((isSelf ? "* " : "  ") + inst.name + (isSelf ? " (THIS)" : ""), rowR, juce::Justification::centredLeft, 1);
        }
    }

    g.restoreState();

    // Top status strip inside OLED
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    juce::String modeLabel = params.midSideMode
        ? (editPath == 0 ? juce::String::fromUTF8("M/S  \xE2\x80\xA2  EDITING MID")
                         : juce::String::fromUTF8("M/S  \xE2\x80\xA2  EDITING SIDE"))
        : (params.linkChannels ? juce::String("STEREO LINKED")
                               : (editPath == 0 ? juce::String::fromUTF8("DUAL MONO  \xE2\x80\xA2  EDITING LEFT")
                                                : juce::String::fromUTF8("DUAL MONO  \xE2\x80\xA2  EDITING RIGHT")));
    g.setColour(curveColour.withAlpha(0.9f));
    g.drawText(modeLabel, 12, 4, 240, 14, juce::Justification::centredLeft);

    if (params.autoGain)
    {
        const juce::String agText = "AUTO " + juce::String(latestMeters.autoGainDb >= 0.0f ? "+" : "")
                                  + juce::String(latestMeters.autoGainDb, 1) + " dB";
        g.setColour(kGold);
        g.drawText(agText, juce::roundToInt(bounds.getWidth() - 370), 4, 110, 14, juce::Justification::centredRight);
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
    else if (draggedBand >= NEQ::params::bandCount)
    {
        const int ebIdx = draggedBand - NEQ::params::bandCount;
        const auto eb = processor.getDsp().getExtraBand(ebIdx);
        const juce::String fStr = eb.freqHz >= 1000.0f ? juce::String(eb.freqHz / 1000.0f, 2) + " kHz"
                                                       : juce::String(juce::roundToInt(eb.freqHz)) + " Hz";
        const juce::String tip = "B" + juce::String(draggedBand + 1) + "  " + fStr + "  "
                               + (eb.gainDb >= 0.0f ? "+" : "") + juce::String(eb.gainDb, 1) + " dB  Q "
                               + juce::String(eb.q, 2);
        auto tipRect = juce::Rectangle<float>(bounds.getCentreX() - 130.0f, 4.0f, 260.0f, 16.0f);
        g.setColour(juce::Colour::fromRGBA(18, 22, 28, 220));
        g.fillRoundedRectangle(tipRect, 4.0f);
        g.setColour(nbundle::theme::kCyan);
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
    for (int ebIdx = 0; ebIdx < NEQ::kExtraBandCount; ++ebIdx)
    {
        const auto eb = processor.getDsp().getExtraBand(ebIdx);
        if (!eb.enabled) continue;
        const juce::Point<float> pt(freqToX(eb.freqHz, plot), dbToY(eb.gainDb, plot));
        const float d = pos.getDistanceFrom(pt);
        if (d < bestDist)
        {
            bestDist = d;
            best = NEQ::params::bandCount + ebIdx;
        }
    }
    return best;
}

void EqOledDisplay::showExtraBandMenu(int extraIdx)
{
    const auto cur = processor.getDsp().getExtraBand(extraIdx);
    juce::PopupMenu menu;
    static constexpr std::array<const char*, 7> kTypeNames { "Bell", "Low Shelf", "High Shelf", "Notch", "Band Pass", "All Pass", "Tilt" };
    for (int t = 0; t < 7; ++t)
        menu.addItem(t + 1, juce::String("Shape: ") + kTypeNames[static_cast<size_t>(t)], true, static_cast<int>(cur.type) == t);
    menu.addSeparator();
    static constexpr std::array<const char*, 3> kPlNames { "Stereo", "Mid Only", "Side Only" };
    for (int pl = 0; pl < 3; ++pl)
        menu.addItem(20 + pl, juce::String("Placement: ") + kPlNames[static_cast<size_t>(pl)], true, cur.placement == pl);
    menu.addSeparator();
    menu.addItem(90, "Delete Band");
    menu.addItem(91, "Clear All Extra Bands");

    juce::Component::SafePointer<EqOledDisplay> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safeThis, extraIdx](int choice)
    {
        if (safeThis == nullptr || choice <= 0) return;
        auto spec = safeThis->processor.getDsp().getExtraBand(extraIdx);
        if (choice >= 1 && choice <= 7)
        {
            spec.type = static_cast<NEQ::ExtraBandType>(choice - 1);
            safeThis->processor.getDsp().setExtraBand(extraIdx, spec);
        }
        else if (choice >= 20 && choice <= 22)
        {
            spec.placement = choice - 20;
            safeThis->processor.getDsp().setExtraBand(extraIdx, spec);
        }
        else if (choice == 90)
        {
            spec.enabled = false;
            safeThis->processor.getDsp().setExtraBand(extraIdx, spec);
        }
        else if (choice == 91)
        {
            safeThis->processor.getDsp().clearExtraBands();
        }
        safeThis->repaint();
    });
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
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(-12.0f, 12.0f, cur + delta * 1.5f)));
            p->endChangeGesture();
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
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(minQ, maxQ, cur * (1.0f + delta * 0.15f))));
            p->endChangeGesture();
        }
    }
}

void EqOledDisplay::toggleBandEnable(int pathIdx, int bandIdx)
{
    auto& state = processor.getState();
    const auto ids = NEQ::params::idsForPath(pathIdx);
    const juce::String enIds[4] { ids.lfEnable, ids.lmfEnable, ids.hmfEnable, ids.hfEnable };
    if (auto* p = state.getParameter(enIds[bandIdx]))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->getValue() >= 0.5f ? 0.0f : 1.0f);
        p->endChangeGesture();
    }
}

void EqOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    const int hit = hitTestBand(e.position, plot);
    if (hit < 0)
        return;

    if (hit >= NEQ::params::bandCount)
    {
        const int ebIdx = hit - NEQ::params::bandCount;
        if (e.mods.isRightButtonDown())
        {
            showExtraBandMenu(ebIdx);
            return;
        }
        draggedBand = hit;
        repaint();
        return;
    }

    if (e.mods.isRightButtonDown())
    {
        toggleBandEnable(getEditPath(), hit);
        return;
    }

    auto& state = processor.getState();
    const auto ids = NEQ::params::idsForPath(getEditPath());
    const juce::String freqIds[4] { ids.lfFreq, ids.lmfFreq, ids.hmfFreq, ids.hfFreq };
    const juce::String gainIds[4] { ids.lfGain, ids.lmfGain, ids.hmfGain, ids.hfGain };

    draggedFreqParam = state.getParameter(freqIds[hit]);
    draggedGainParam = state.getParameter(gainIds[hit]);
    if (draggedFreqParam != nullptr) draggedFreqParam->beginChangeGesture();
    if (draggedGainParam != nullptr) draggedGainParam->beginChangeGesture();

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
    if (draggedBand >= NEQ::params::bandCount)
    {
        const int ebIdx = draggedBand - NEQ::params::bandCount;
        auto spec = processor.getDsp().getExtraBand(ebIdx);
        spec.freqHz = juce::jlimit(20.0f, 22000.0f, freq);
        spec.gainDb = gain;
        processor.getDsp().setExtraBand(ebIdx, spec);
        repaint();
        return;
    }
    setBandParam(getEditPath(), draggedBand, freq, gain);
    repaint();
}

void EqOledDisplay::mouseUp(const juce::MouseEvent&)
{
    if (draggedFreqParam != nullptr)
    {
        draggedFreqParam->endChangeGesture();
        draggedFreqParam = nullptr;
    }
    if (draggedGainParam != nullptr)
    {
        draggedGainParam->endChangeGesture();
        draggedGainParam = nullptr;
    }
    draggedBand = -1;
    repaint();
}

void EqOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    const int hit = hitTestBand(e.position, plot);
    if (hit >= 0 && hit < NEQ::params::bandCount)
    {
        auto& state = processor.getState();
        const auto ids = NEQ::params::idsForPath(getEditPath());
        const juce::String gainIds[4] { ids.lfGain, ids.lmfGain, ids.hmfGain, ids.hfGain };
        if (auto* gp = state.getParameter(gainIds[hit]))
        {
            gp->beginChangeGesture();
            gp->setValueNotifyingHost(gp->convertTo0to1(0.0f));
            gp->endChangeGesture();
        }
    }
    else if (hit >= NEQ::params::bandCount)
    {
        // Double-click an extra band to delete it
        const int ebIdx = hit - NEQ::params::bandCount;
        auto spec = processor.getDsp().getExtraBand(ebIdx);
        spec.enabled = false;
        processor.getDsp().setExtraBand(ebIdx, spec);
        repaint();
    }
    else if (plot.contains(e.position))
    {
        // Double-click empty plot area to create a new precision band (up to 20 total)
        for (int i = 0; i < NEQ::kExtraBandCount; ++i)
        {
            if (!processor.getDsp().getExtraBand(i).enabled)
            {
                NEQ::ExtraBandSpec spec;
                spec.enabled = true;
                spec.type = NEQ::ExtraBandType::Bell;
                spec.freqHz = juce::jlimit(20.0f, 22000.0f, xToFreq(e.position.x, plot));
                spec.gainDb = juce::jlimit(-15.0f, 15.0f, yToDb(e.position.y, plot));
                spec.q = 1.4f;
                spec.placement = NEQ::params::placeStereo;
                processor.getDsp().setExtraBand(i, spec);
                repaint();
                break;
            }
        }
    }
}

void EqOledDisplay::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto plot = getPlotArea();
    const int hit = hitTestBand(e.position, plot);
    if (hit >= 0 && hit < NEQ::params::bandCount)
    {
        adjustBandQOrDyn(getEditPath(), hit, wheel.deltaY * 4.0f, e.mods.isAltDown());
    }
    else if (hit >= NEQ::params::bandCount)
    {
        const int ebIdx = hit - NEQ::params::bandCount;
        auto spec = processor.getDsp().getExtraBand(ebIdx);
        spec.q = juce::jlimit(0.2f, 16.0f, spec.q * (1.0f + wheel.deltaY * 0.6f));
        processor.getDsp().setExtraBand(ebIdx, spec);
        repaint();
    }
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
    powerButton.getProperties().set("powerIcon", true);
    powerButton.getProperties().set("solidOn", true);
    powerButton.setTooltip("Master EQ Bypass");
    addAndMakeVisible(powerButton);
    globalButtonAttachments.emplace_back(std::make_unique<ButtonAttachment>(state, NEQ::params::eqIn, powerButton));

    prevPresetBtn.setTooltip("Previous Preset");
    nextPresetBtn.setTooltip("Next Preset");
    savePresetBtn.setTooltip("Save User Preset");
    prevPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    nextPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(1); };
    presetDisplay.onClick = [this]
    {
        if (!presetBrowser) return;
        if (presetBrowser->isOpen()) presetBrowser->close();
        else presetBrowser->open();
    };
    savePresetBtn.onClick = [this] { savePresetDialog(); };

    slotABtn.getProperties().set("solidOn", true);
    slotBBtn.getProperties().set("solidOn", true);
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshHeaderState(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshHeaderState(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); };

    extScBtn.getProperties().set("accent", kIceBlue.toDisplayString(false));
    deltaBtn.getProperties().set("accent", kAmberDyn.toDisplayString(false));
    clipBtn.getProperties().set("accent", juce::Colour::fromRGB(235, 92, 92).toDisplayString(false));
    extScBtn.setTooltip("Key Dynamic EQ from External Sidechain Bus");
    deltaBtn.setTooltip("Audition Latency-Aligned EQ Difference (Wet - Dry)");
    clipBtn.setTooltip("ADAA Soft-Clipper at -0.3 dBFS");
    phaseBtn.setTooltip("Phase Mode: MIN / NAT (2x+) / LIN (Linear Phase FFT)");
    linResBtn.setTooltip("Linear Phase Resolution: LOW / MED / HIGH");
    osBtn.setTooltip("Oversampling Factor: 1x / 2x / 4x / 8x");
    scaleBtn.setTooltip("UI Scale Factor");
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

    linResBtn.getProperties().set("accent", kGold.toDisplayString(false));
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

    // OLED Display & Pro-Q 4 Toolbar (MATCH / HUB / SPEC / RTA) & Meter
    oledDisplay = std::make_unique<EqOledDisplay>(processor, [this] { return activeEditPath; });
    addAndMakeVisible(*oledDisplay);

    matchBtn.getProperties().set("accent", kGold.toDisplayString(false));
    matchBtn.setTooltip("Spectrum EQ Match: capture Reference & Source and solve EQ curve");
    matchBtn.onClick = [this] { showEqMatchMenu(); };
    addAndMakeVisible(matchBtn);

    hubToggleBtn.setClickingTogglesState(true);
    hubToggleBtn.getProperties().set("accent", nbundle::theme::kRedAlert.toDisplayString(false));
    hubToggleBtn.setTooltip("Cross-Instance Hub: view active nEQ tracks & frequency collisions");
    hubToggleBtn.onClick = [this] { oledDisplay->setShowHub(hubToggleBtn.getToggleState()); };
    addAndMakeVisible(hubToggleBtn);

    specToggleBtn.setClickingTogglesState(true);
    specToggleBtn.getProperties().set("accent", nbundle::theme::kCyan.toDisplayString(false));
    specToggleBtn.setTooltip("Toggle Spectral Dynamics (WOLA per-bin resonance suppressor) controls");
    specToggleBtn.onClick = [this]
    {
        showSpecDrawer = specToggleBtn.getToggleState();
        specDepthSlider.setVisible(showSpecDrawer);
        specThreshSlider.setVisible(showSpecDrawer);
        specLowHzSlider.setVisible(showSpecDrawer);
        specHighHzSlider.setVisible(showSpecDrawer);
        repaint();
    };
    addAndMakeVisible(specToggleBtn);

    rtaToggleBtn.setClickingTogglesState(true);
    rtaToggleBtn.setToggleState(true, juce::dontSendNotification);
    rtaToggleBtn.onClick = [this] { oledDisplay->setShowRta(rtaToggleBtn.getToggleState()); };
    addAndMakeVisible(rtaToggleBtn);
    addAndMakeVisible(ledMeter);

    // Floating Spectral Dynamics drawer knobs (bound directly to APVTS)
    const auto cyanHex = nbundle::theme::kCyan.toDisplayString(false);
    configureRotary(specDepthSlider, cyanHex, false, 0.0);
    configureRotary(specThreshSlider, cyanHex, false, -18.0);
    configureRotary(specLowHzSlider, cyanHex, false, 250.0);
    configureRotary(specHighHzSlider, cyanHex, false, 8000.0);
    for (auto* s : { &specDepthSlider, &specThreshSlider, &specLowHzSlider, &specHighHzSlider })
        addChildComponent(*s);
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::spectralDynDepth, specDepthSlider));
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::spectralDynThresh, specThreshSlider));
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::spectralDynLowHz, specLowHzSlider));
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::spectralDynHighHz, specHighHzSlider));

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
    linkBtn.getProperties().set("solidOn", true);
    msModeBtn.getProperties().set("accent", kIceBlue.toDisplayString(false));
    autoGainBtn.getProperties().set("accent", kEmeraldDyn.toDisplayString(false));
    blackBtn.getProperties().set("accent", kAmberDyn.toDisplayString(false));
    pathABtn.getProperties().set("solidOn", true);
    pathBBtn.getProperties().set("solidOn", true);
    pathBBtn.getProperties().set("accent", kIceBlue.toDisplayString(false));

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
    configureRotary(inputGainSlider, kGold.toDisplayString(false), true, 0.0);
    configureRotary(outputGainSlider, kGold.toDisplayString(false), true, 0.0);
    configureRotary(driveSlider, kAmberDyn.toDisplayString(false), false, 0.0);
    configureRotary(widthSlider, kIceBlue.toDisplayString(false), true, 100.0);

    for (auto* s : { &inputGainSlider, &outputGainSlider, &driveSlider, &widthSlider })
        addAndMakeVisible(*s);

    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::inputGain, inputGainSlider));
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::outputGain, outputGainSlider));
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::drive, driveSlider));
    globalSliderAttachments.emplace_back(std::make_unique<SliderAttachment>(state, NEQ::params::stereoWidth, widthSlider));

    // HPF / LPF End Filters
    configureRotary(hpfFreqSlider, kTextPrimary.toDisplayString(false), false, 25.0);
    configureRotary(lpfFreqSlider, kTextPrimary.toDisplayString(false), false, 22000.0);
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
        const auto colStr = kBandColours[static_cast<size_t>(b)].toDisplayString(false);

        bc.enableButton.setButtonText("ON");
        bc.enableButton.getProperties().set("accent", colStr);
        bc.bellButton.setButtonText("BELL");
        bc.bellButton.getProperties().set("accent", colStr);
        bc.soloButton.getProperties().set("accent", kAmberDyn.toDisplayString(false));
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

        bc.placeButton.getProperties().set("accent", kIceBlue.toDisplayString(false));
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
        configureRotary(bc.dynThreshSlider, kAmberDyn.toDisplayString(false), false, -18.0);
        configureRotary(bc.dynRangeSlider, kEmeraldDyn.toDisplayString(false), true, 0.0);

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
                e.name = juce::String::fromUTF8(factory[i].name);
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
    nbundle::configureRotary(s, accentHex, bipolar, defaultVal);
    s.setRotaryParameters(kRotaryStart, kRotaryEnd, true);
    s.setMouseDragSensitivity(160);
    s.setTooltip("Drag to adjust; double-click to reset; right-click for numeric entry");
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
    juce::Component::SafePointer<NEQAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis](const juce::FileChooser& fc)
        {
            if (safeThis == nullptr)
                return;
            auto f = fc.getResult();
            if (f != juce::File())
            {
                if (!f.hasFileExtension("neqpreset"))
                    f = f.withFileExtension("neqpreset");
                if (safeThis->processor.savePresetToFile(f))
                {
                    safeThis->currentUserPresetPath = f.getFullPathName();
                    if (safeThis->presetBrowser)
                        safeThis->presetBrowser->refresh();
                    safeThis->refreshHeaderState();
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
        bc.placeButton.getProperties().set("accent", (place == NEQ::params::placeMid ? kGold : kIceBlue).toDisplayString(false));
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
    g.setFont(nbundle::theme::makeUiFont(9.0f, true));
    g.setColour(kTextMuted);
    g.drawText(label, b.getX() - 6, b.getY() - 13, b.getWidth() + 12, 12, juce::Justification::centred);

    g.setFont(nbundle::theme::makeMonoFont(9.8f, s.isMouseOverOrDragging()));
    g.setColour(s.isEnabled() ? (s.isMouseOverOrDragging() ? nbundle::theme::kGoldBright : kTextPrimary) : kTextMuted);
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

    // Floating Spectral Dynamics Drawer backdrop (rendered cleanly over bottom-right of OLED when SPEC is open)
    if (showSpecDrawer)
    {
        const auto drawer = juce::Rectangle<float>(496.0f, 238.0f, 286.0f, 84.0f);
        g.setColour(juce::Colour::fromRGBA(11, 14, 20, 238));
        g.fillRoundedRectangle(drawer, 6.0f);
        g.setColour(nbundle::theme::kCyan.withAlpha(0.75f));
        g.drawRoundedRectangle(drawer, 6.0f, 1.2f);
        g.setFont(nbundle::theme::makeUiFont(8.5f, true));
        g.setColour(nbundle::theme::kCyan);
        g.drawText("SPECTRAL DYNAMICS (WOLA)", 506, 241, 180, 12, juce::Justification::centredLeft);
        drawKnobReadout(g, specDepthSlider,  "DEPTH",  fmtDb(specDepthSlider.getValue(), false));
        drawKnobReadout(g, specThreshSlider, "THRESH", fmtDb(specThreshSlider.getValue(), false));
        drawKnobReadout(g, specLowHzSlider,  "LOW",    fmtFreq(specLowHzSlider.getValue()));
        drawKnobReadout(g, specHighHzSlider, "HIGH",   fmtFreq(specHighHzSlider.getValue()));
    }
}

void NEQAudioProcessorEditor::showEqMatchMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "1. Capture Reference Spectrum (Live)");
    menu.addItem(2, "2. Capture Source Spectrum (Live)");
    menu.addSeparator();
    const bool ready = processor.getDsp().hasMatchProfiles();
    menu.addItem(3, "Apply EQ Match (100%)", ready);
    menu.addItem(4, "Apply EQ Match (50%)", ready);

    juce::Component::SafePointer<NEQAudioProcessorEditor> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safeThis](int choice)
    {
        if (safeThis == nullptr || choice <= 0) return;
        auto& dsp = safeThis->processor.getDsp();
        if (choice == 1) dsp.captureMatchReferenceLive();
        else if (choice == 2) dsp.captureMatchSourceLive();
        else if (choice == 3) dsp.solveEqMatch(safeThis->processor.getState(), 100.0f);
        else if (choice == 4) dsp.solveEqMatch(safeThis->processor.getState(), 50.0f);
        safeThis->repaint();
    });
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
    matchBtn.setBounds(584, 62, 50, 18);
    hubToggleBtn.setBounds(638, 62, 42, 18);
    specToggleBtn.setBounds(684, 62, 46, 18);
    rtaToggleBtn.setBounds(734, 62, 44, 18);
    ledMeter.setBounds(1058, 56, 48, 274);

    // Floating Spectral Dynamics Drawer Knobs
    specDepthSlider.setBounds(510, 268, 42, 40);
    specThreshSlider.setBounds(578, 268, 42, 40);
    specLowHzSlider.setBounds(646, 268, 42, 40);
    specHighHzSlider.setBounds(714, 268, 42, 40);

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

#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1180;
constexpr int kBaseHeight = 720;
constexpr std::array<float, 4> kUiScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

const juce::Colour kBgObsidian   { 0xff0d0f13 };
const juce::Colour kCardBg       { 0xff141820 };
const juce::Colour kCardBorder   { 0xff242a36 };
const juce::Colour kCtrlBg       { 0xff191e28 };
const juce::Colour kTextMain     { 0xffe8ecf2 };
const juce::Colour kTextMuted    { 0xff8b94a5 };
const juce::Colour kGold         { 0xffeab354 };
const juce::Colour kCoral        { 0xffe87b4a };
const juce::Colour kSky          { 0xff4ea8e8 };
const juce::Colour kEmerald      { 0xff42c288 };
const juce::Colour kAmber        { 0xfff0a038 };
const juce::Colour kCyan         { 0xff42b8d4 };
const juce::Colour kRedAlert     { 0xffe05252 };

void setParamNormalized(juce::AudioProcessorValueTreeState& state, const juce::String& id, float plainVal)
{
    if (auto* p = state.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(plainVal));
}

float getParamPlain(juce::AudioProcessorValueTreeState& state, const char* id, float defVal = 0.0f)
{
    if (auto* v = state.getRawParameterValue(id))
        return v->load(std::memory_order_relaxed);
    return defVal;
}
} // namespace

// ============================================================================
// Obsidian & Champagne Gold LookAndFeel
// ============================================================================
NStripLookAndFeel::NStripLookAndFeel()
{
    setColour(juce::ResizableWindow::backgroundColourId, kBgObsidian);
    setColour(juce::TextButton::buttonColourId, kCtrlBg);
    setColour(juce::TextButton::buttonOnColourId, kGold);
    setColour(juce::TextButton::textColourOffId, kTextMain);
    setColour(juce::TextButton::textColourOnId, kBgObsidian);
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff141820));
    setColour(juce::PopupMenu::textColourId, kTextMain);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, kGold.withAlpha(0.25f));
    setColour(juce::PopupMenu::highlightedTextColourId, kGold);
}

void NStripLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                         float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                         juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                               static_cast<float>(width), static_cast<float>(height)).reduced(2.0f);
    const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float arcRadius = radius - 2.0f;
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    const auto accentHex = slider.getProperties().getWithDefault("accent", "eab354").toString();
    const auto accent = juce::Colour::fromString("ff" + accentHex);
    const bool bipolar = static_cast<bool>(slider.getProperties().getWithDefault("bipolar", false));

    // Background track arc
    juce::Path bgArc;
    bgArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(juce::Colour(0xff232936));
    g.strokePath(bgArc, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Active value arc
    juce::Path valArc;
    const float startA = bipolar ? (0.5f * (rotaryStartAngle + rotaryEndAngle)) : rotaryStartAngle;
    if (std::abs(angle - startA) > 0.01f)
    {
        valArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                             std::min(startA, angle), std::max(startA, angle), true);
        g.setColour(accent);
        g.strokePath(valArc, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Metallic dark knob body
    const float knobR = std::max(8.0f, radius - 6.0f);
    juce::ColourGradient bodyGrad(juce::Colour(0xff2a303d), centre.x, centre.y - knobR,
                                  juce::Colour(0xff13171f), centre.x, centre.y + knobR, false);
    g.setGradientFill(bodyGrad);
    g.fillEllipse(centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f);

    g.setColour(juce::Colour(0xff3a4252).withAlpha(0.75f));
    g.drawEllipse(centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f, 1.0f);

    // Crisp pointer line
    juce::Path pointer;
    const float pLen = knobR * 0.62f;
    pointer.startNewSubPath(0.0f, -knobR * 0.20f);
    pointer.lineTo(0.0f, -knobR + 2.2f);
    g.setColour(kTextMain);
    g.strokePath(pointer, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                 juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
    (void) pLen;
}

void NStripLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                             const juce::Colour&, bool isHighlighted, bool isDown)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    const bool isOn = button.getToggleState();

    const auto accentHex = button.getProperties().getWithDefault("accent", "eab354").toString();
    const auto accent = juce::Colour::fromString("ff" + accentHex);
    const bool solidOn = static_cast<bool>(button.getProperties().getWithDefault("solidOn", false));

    juce::Colour fill = kCtrlBg;
    juce::Colour border = kCardBorder;

    if (isOn)
    {
        fill = solidOn ? accent : accent.withAlpha(0.18f);
        border = accent;
    }
    else if (isDown)
    {
        fill = juce::Colour(0xff252b38);
    }
    else if (isHighlighted)
    {
        fill = juce::Colour(0xff202633);
        border = juce::Colour(0xff3b4456);
    }

    g.setColour(fill);
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(border);
    g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
}

void NStripLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                         bool isHighlighted, bool isDown)
{
    drawButtonBackground(g, button, kCtrlBg, isHighlighted, isDown);

    const bool isOn = button.getToggleState();
    const auto accentHex = button.getProperties().getWithDefault("accent", "eab354").toString();
    const auto accent = juce::Colour::fromString("ff" + accentHex);
    const bool solidOn = static_cast<bool>(button.getProperties().getWithDefault("solidOn", false));

    if (button.getProperties().contains("powerIcon"))
    {
        const auto c = button.getLocalBounds().toFloat().getCentre();
        const float r = 6.5f;
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, r, r, 0.0f, 0.55f, juce::MathConstants<float>::twoPi - 0.55f, true);
        g.setColour(isOn ? kBgObsidian : kTextMuted);
        g.strokePath(arc, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.drawLine(c.x, c.y - r - 1.5f, c.x, c.y - 1.0f, 2.0f);
        return;
    }

    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    g.setColour(isOn ? (solidOn ? kBgObsidian : accent) : kTextMuted);
    g.drawText(button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, false);
}

// ============================================================================
// Interactive OLED Display (EQ+RTA / Preamp Transfer / Dynamics History)
// ============================================================================
StripOledDisplay::StripOledDisplay(NStripAudioProcessor& proc) : processor(proc)
{
    preSpectrumDb.fill(-96.0f);
    postSpectrumDb.fill(-96.0f);
}

void StripOledDisplay::updateData(const NStrip::MeterSnapshot& meters)
{
    latestMeters = meters;

    if (viewMode == viewEqRta)
    {
        processor.getDsp().copyRtaBuffers(preRaw, postRaw);
        auto computeSpec = [&](const std::array<float, NStrip::Processor::kRtaFftSize>& raw,
                               std::array<float, NStrip::Processor::kRtaFftSize / 2>& outDb) {
            std::copy(raw.begin(), raw.end(), fftWork.begin());
            std::fill(fftWork.begin() + NStrip::Processor::kRtaFftSize, fftWork.end(), 0.0f);
            rtaWindow.multiplyWithWindowingTable(fftWork.data(), NStrip::Processor::kRtaFftSize);
            rtaFft.performFrequencyOnlyForwardTransform(fftWork.data());

            constexpr float norm = 2.0f / static_cast<float>(NStrip::Processor::kRtaFftSize);
            for (size_t i = 0; i < outDb.size(); ++i)
            {
                const float mag = fftWork[i] * norm;
                const float db = 20.0f * std::log10(std::max(1.0e-5f, mag));
                outDb[i] = outDb[i] * 0.72f + db * 0.28f;
            }
        };
        computeSpec(preRaw, preSpectrumDb);
        computeSpec(postRaw, postSpectrumDb);
    }
    else if (viewMode == viewDynamics)
    {
        processor.getDsp().copyDynamicsHistory(compHistory, gateHistory);
    }

    repaint();
}

juce::Rectangle<float> StripOledDisplay::getPlotArea() const noexcept
{
    return getLocalBounds().toFloat().reduced(10.0f, 10.0f).withTrimmedTop(16.0f).withTrimmedBottom(14.0f).withTrimmedLeft(22.0f);
}

float StripOledDisplay::freqToX(float freqHz, juce::Rectangle<float> plot) const noexcept
{
    const float f = std::clamp(freqHz, 20.0f, 22000.0f);
    const float norm = std::log10(f / 20.0f) / std::log10(22000.0f / 20.0f);
    return plot.getX() + norm * plot.getWidth();
}

float StripOledDisplay::xToFreq(float x, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return 20.0f * std::pow(22000.0f / 20.0f, norm);
}

float StripOledDisplay::dbToY(float db, juce::Rectangle<float> plot) const noexcept
{
    const float norm = (18.0f - std::clamp(db, -18.0f, 18.0f)) / 36.0f;
    return plot.getY() + norm * plot.getHeight();
}

float StripOledDisplay::yToDb(float y, juce::Rectangle<float> plot) const noexcept
{
    const float norm = std::clamp((y - plot.getY()) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);
    return 18.0f - norm * 36.0f;
}

void StripOledDisplay::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff090b0f));
    g.fillRoundedRectangle(b, 6.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(b.reduced(0.5f), 6.0f, 1.0f);

    const auto plot = getPlotArea();

    if (viewMode == viewEqRta)
        paintEqRta(g, plot);
    else if (viewMode == viewPreamp)
        paintPreampTransfer(g, plot);
    else
        paintDynamicsHistory(g, plot);
}

void StripOledDisplay::paintEqRta(juce::Graphics& g, juce::Rectangle<float> plot)
{
    auto& state = processor.getState();
    const double sr = processor.getActiveSampleRate();

    // Frequency grid
    static constexpr std::array<float, 9> freqs { 30.f, 60.f, 120.f, 250.f, 500.f, 1000.f, 2500.f, 6000.f, 14000.f };
    static constexpr std::array<const char*, 9> fLabels { "30", "60", "120", "250", "500", "1k", "2.5k", "6k", "14k" };
    g.setFont(juce::FontOptions(9.0f));

    for (size_t i = 0; i < freqs.size(); ++i)
    {
        const float x = freqToX(freqs[i], plot);
        g.setColour(juce::Colour(0xff1b202b));
        g.drawVerticalLine(static_cast<int>(x), plot.getY(), plot.getBottom());
        g.setColour(kTextMuted.withAlpha(0.75f));
        g.drawText(fLabels[i], static_cast<int>(x) - 16, static_cast<int>(plot.getBottom()) + 1, 32, 12, juce::Justification::centred);
    }

    // dB grid
    for (int db : { -12, -6, 0, 6, 12 })
    {
        const float y = dbToY(static_cast<float>(db), plot);
        g.setColour(db == 0 ? juce::Colour(0xff2e3545) : juce::Colour(0xff191e28));
        g.drawHorizontalLine(static_cast<int>(y), plot.getX(), plot.getRight());
        g.setColour(kTextMuted.withAlpha(0.75f));
        g.drawText(db > 0 ? ("+" + juce::String(db)) : juce::String(db),
                   static_cast<int>(plot.getX()) - 22, static_cast<int>(y) - 6, 20, 12, juce::Justification::centredRight);
    }

    // Post-EQ RTA Spectrum Fill
    {
        juce::Path rtaPath;
        const int numBins = static_cast<int>(postSpectrumDb.size());
        const float binHz = static_cast<float>(sr) / static_cast<float>(NStrip::Processor::kRtaFftSize);
        bool started = false;
        for (int px = 0; px < static_cast<int>(plot.getWidth()); px += 2)
        {
            const float x = plot.getX() + static_cast<float>(px);
            const float f = xToFreq(x, plot);
            const int bin = std::clamp(static_cast<int>(f / binHz), 1, numBins - 1);
            const float db = postSpectrumDb[static_cast<size_t>(bin)];
            const float yNorm = std::clamp((db + 84.0f) / 84.0f, 0.0f, 1.0f);
            const float y = plot.getBottom() - yNorm * plot.getHeight();
            if (!started)
            {
                rtaPath.startNewSubPath(x, plot.getBottom());
                rtaPath.lineTo(x, y);
                started = true;
            }
            else
            {
                rtaPath.lineTo(x, y);
            }
        }
        if (started)
        {
            rtaPath.lineTo(plot.getRight(), plot.getBottom());
            rtaPath.closeSubPath();
            g.setColour(kGold.withAlpha(0.11f));
            g.fillPath(rtaPath);
            g.setColour(kGold.withAlpha(0.32f));
            g.strokePath(rtaPath, juce::PathStrokeType(1.0f));
        }
    }

    // Composite EQ + Filter Curve (live Dynamic EQ + subtle static reference when dynamic is active)
    bool anyDynMoving = false;
    for (float d : latestMeters.eqDynGainDb)
        if (std::abs(d) > 0.05f) anyDynMoving = true;

    if (anyDynMoving)
    {
        juce::Path staticCurve;
        const int steps = std::max(64, static_cast<int>(plot.getWidth() * 0.5f));
        for (int s = 0; s <= steps; ++s)
        {
            const float t = static_cast<float>(s) / static_cast<float>(steps);
            const float x = plot.getX() + t * plot.getWidth();
            const float f = xToFreq(x, plot);
            const float db = static_cast<float>(processor.getDsp().evaluateEqAndFilterMagnitudeDb(f, state, sr, nullptr));
            const float y = dbToY(db, plot);
            if (s == 0) staticCurve.startNewSubPath(x, y);
            else        staticCurve.lineTo(x, y);
        }
        g.setColour(kGold.withAlpha(0.32f));
        g.strokePath(staticCurve, juce::PathStrokeType(1.1f));
    }

    juce::Path curve;
    juce::Path fillCurve;
    const float zeroY = dbToY(0.0f, plot);
    const int steps = std::max(64, static_cast<int>(plot.getWidth() * 0.5f));
    for (int s = 0; s <= steps; ++s)
    {
        const float t = static_cast<float>(s) / static_cast<float>(steps);
        const float x = plot.getX() + t * plot.getWidth();
        const float f = xToFreq(x, plot);
        const float db = static_cast<float>(processor.getDsp().evaluateEqAndFilterMagnitudeDb(f, state, sr, &latestMeters.eqDynGainDb));
        const float y = dbToY(db, plot);
        if (s == 0)
        {
            curve.startNewSubPath(x, y);
            fillCurve.startNewSubPath(x, zeroY);
            fillCurve.lineTo(x, y);
        }
        else
        {
            curve.lineTo(x, y);
            fillCurve.lineTo(x, y);
        }
    }
    fillCurve.lineTo(plot.getRight(), zeroY);
    fillCurve.closeSubPath();

    g.setColour(kGold.withAlpha(0.14f));
    g.fillPath(fillCurve);
    g.setColour(kGold);
    g.strokePath(curve, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Draggable 4 Band Nodes
    struct BandNode { const char* enId; const char* fId; const char* gId; const char* plId; juce::Colour col; const char* tag; };
    const std::array<BandNode, 4> nodes {{
        { NStrip::params::lfEnable,  NStrip::params::lfFreq,  NStrip::params::lfGain,  NStrip::params::lfPlacement,  kCoral,   "1" },
        { NStrip::params::lmfEnable, NStrip::params::lmfFreq, NStrip::params::lmfGain, NStrip::params::lmfPlacement, kSky,     "2" },
        { NStrip::params::hmfEnable, NStrip::params::hmfFreq, NStrip::params::hmfGain, NStrip::params::hmfPlacement, kEmerald, "3" },
        { NStrip::params::hfEnable,  NStrip::params::hfFreq,  NStrip::params::hfGain,  NStrip::params::hfPlacement,  kGold,    "4" }
    }};

    const float eqScale = getParamPlain(state, NStrip::params::eqScale, 100.0f) * 0.01f;
    for (int i = 0; i < 4; ++i)
    {
        const bool en = getParamPlain(state, nodes[i].enId, 1.0f) > 0.5f;
        const int pl  = std::clamp(static_cast<int>(std::lround(getParamPlain(state, nodes[i].plId, 0.0f))), 0, 2);
        const float fx = freqToX(getParamPlain(state, nodes[i].fId, 500.0f), plot);
        const float gy = dbToY(getParamPlain(state, nodes[i].gId, 0.0f) * eqScale, plot);
        const float r = (draggedBand == i) ? 8.5f : 7.0f;
        g.setColour(en ? nodes[i].col.withAlpha(0.28f) : kCtrlBg);
        g.fillEllipse(fx - r, gy - r, r * 2.0f, r * 2.0f);
        g.setColour(en ? nodes[i].col : kTextMuted);
        g.drawEllipse(fx - r, gy - r, r * 2.0f, r * 2.0f, 1.6f);
        g.setFont(juce::FontOptions(pl == 0 ? 9.0f : 7.8f, juce::Font::bold));
        g.setColour(kTextMain);
        const juce::String tagTxt = (pl == 0) ? juce::String(nodes[i].tag)
                                              : (juce::String(nodes[i].tag) + (pl == 1 ? "M" : "S"));
        g.drawText(tagTxt, static_cast<int>(fx - 9), static_cast<int>(gy - 6), 18, 12, juce::Justification::centred);
    }

    // Top-left status tag + live AUTO gain readout (matches nEQ / nComp)
    const bool eqPre = getParamPlain(state, NStrip::params::eqPreDyn, 0.0f) > 0.5f;
    const bool autoOn = getParamPlain(state, NStrip::params::autoGain, 0.0f) > 0.5f;
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.setColour(kGold.withAlpha(0.85f));
    g.drawText(eqPre ? "FLOW: PRE > FLT > EQ > DYN > OUT" : "FLOW: PRE > FLT > DYN > EQ > OUT",
               12, 5, 220, 14, juce::Justification::centredLeft);

    if (autoOn)
    {
        const float ag = latestMeters.autoGainDb;
        const juce::String txt = "AUTO " + juce::String(ag >= 0.0f ? "+" : "") + juce::String(ag, 1) + " dB";
        g.setColour(kEmerald);
        g.drawText(txt, 224, 5, 92, 14, juce::Justification::centredRight);
    }
}

void StripOledDisplay::paintPreampTransfer(juce::Graphics& g, juce::Rectangle<float> plot)
{
    auto& state = processor.getState();
    const int model     = static_cast<int>(std::lround(getParamPlain(state, NStrip::params::preModel, 0.0f)));
    const bool isLine   = getParamPlain(state, NStrip::params::preMicLine, 0.0f) > 0.5f;
    const double gainDb = getParamPlain(state, NStrip::params::preGain, 12.0f);
    const double drvPct = getParamPlain(state, NStrip::params::preDrive, 25.0f);
    const double harmPc = getParamPlain(state, NStrip::params::preHarmMorph, 0.0f);
    const bool autoTrim = getParamPlain(state, NStrip::params::preAutoTrim, 1.0f) > 0.5f;

    // Grid
    g.setColour(juce::Colour(0xff1b202b));
    g.drawVerticalLine(static_cast<int>(plot.getCentreX()), plot.getY(), plot.getBottom());
    g.drawHorizontalLine(static_cast<int>(plot.getCentreY()), plot.getX(), plot.getRight());
    g.drawRect(plot, 1.0f);

    // Linear 1:1 reference diagonal
    g.setColour(juce::Colour(0xff2c3342));
    g.drawLine(plot.getX(), plot.getBottom(), plot.getRight(), plot.getY(), 1.0f);

    // Nonlinear transfer curve (-1.0 .. +1.0)
    juce::Path xfer;
    constexpr int N = 120;
    for (int i = 0; i <= N; ++i)
    {
        const double xNorm = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(N);
        const double yRaw  = NStrip::Processor::evaluatePreampTransfer(xNorm, model, isLine, gainDb, drvPct, harmPc, autoTrim);
        const double yClamped = std::clamp(yRaw, -1.15, 1.15) / 1.15;
        const float px = plot.getX() + static_cast<float>((xNorm + 1.0) * 0.5) * plot.getWidth();
        const float py = plot.getCentreY() - static_cast<float>(yClamped) * (plot.getHeight() * 0.48f);
        if (i == 0) xfer.startNewSubPath(px, py);
        else xfer.lineTo(px, py);
    }

    g.setColour(kGold);
    g.strokePath(xfer, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Header readout
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.setColour(kGold);
    const auto desc = NStrip::params::kPreModelDescriptions[static_cast<size_t>(std::clamp(model, 0, NStrip::params::kPreModelCount - 1))];
    g.drawText(juce::String(desc) + (isLine ? "  [LINE]" : "  [MIC XFMR]"),
               12, 5, 340, 14, juce::Justification::centredLeft);

    g.setColour(kTextMuted);
    g.drawText("SATURATION: " + juce::String(static_cast<int>(latestMeters.preampSatPct)) + "%   |   OUT: "
                   + juce::String(latestMeters.preampHeadroomDb, 1) + " dBFS",
               static_cast<int>(plot.getX()), static_cast<int>(plot.getBottom()) + 1,
               static_cast<int>(plot.getWidth()), 13, juce::Justification::centredLeft);
}

void StripOledDisplay::paintDynamicsHistory(juce::Graphics& g, juce::Rectangle<float> plot)
{
    // Grid for 0 .. 24 dB GR
    g.setFont(juce::FontOptions(9.0f));
    for (int db : { 0, 6, 12, 18, 24 })
    {
        const float y = plot.getY() + (static_cast<float>(db) / 24.0f) * plot.getHeight();
        g.setColour(juce::Colour(0xff1b202b));
        g.drawHorizontalLine(static_cast<int>(y), plot.getX(), plot.getRight());
        g.setColour(kTextMuted.withAlpha(0.75f));
        g.drawText("-" + juce::String(db), static_cast<int>(plot.getX()) - 22, static_cast<int>(y) - 6, 20, 12, juce::Justification::centredRight);
    }

    auto drawTrace = [&](const std::array<float, NStrip::Processor::kHistorySize>& hist, juce::Colour col) {
        juce::Path p;
        juce::Path fill;
        fill.startNewSubPath(plot.getX(), plot.getY());
        for (size_t i = 0; i < hist.size(); ++i)
        {
            const float x = plot.getX() + (static_cast<float>(i) / static_cast<float>(hist.size() - 1)) * plot.getWidth();
            const float gr = std::clamp(hist[i], 0.0f, 24.0f);
            const float y = plot.getY() + (gr / 24.0f) * plot.getHeight();
            if (i == 0) p.startNewSubPath(x, y);
            else p.lineTo(x, y);
            fill.lineTo(x, y);
        }
        fill.lineTo(plot.getRight(), plot.getY());
        fill.closeSubPath();
        g.setColour(col.withAlpha(0.16f));
        g.fillPath(fill);
        g.setColour(col);
        g.strokePath(p, juce::PathStrokeType(1.8f));
    };

    drawTrace(gateHistory, kCyan);
    drawTrace(compHistory, kAmber);

    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.setColour(kAmber);
    g.drawText("COMP GR: -" + juce::String(latestMeters.compGrDb, 1) + " dB", 12, 5, 130, 14, juce::Justification::centredLeft);
    g.setColour(kCyan);
    g.drawText("GATE GR: -" + juce::String(latestMeters.gateGrDb, 1) + " dB", 145, 5, 130, 14, juce::Justification::centredLeft);
}

int StripOledDisplay::hitTestBand(juce::Point<float> pos, juce::Rectangle<float> plot) const noexcept
{
    auto& state = processor.getState();
    static constexpr std::array<const char*, 4> fIds { NStrip::params::lfFreq, NStrip::params::lmfFreq, NStrip::params::hmfFreq, NStrip::params::hfFreq };
    static constexpr std::array<const char*, 4> gIds { NStrip::params::lfGain, NStrip::params::lmfGain, NStrip::params::hmfGain, NStrip::params::hfGain };
    const float eqScale = getParamPlain(state, NStrip::params::eqScale, 100.0f) * 0.01f;

    int best = -1;
    float bestDist = 16.0f;
    for (int i = 0; i < 4; ++i)
    {
        const float fx = freqToX(getParamPlain(state, fIds[i], 500.0f), plot);
        const float gy = dbToY(getParamPlain(state, gIds[i], 0.0f) * eqScale, plot);
        const float d = pos.getDistanceFrom({ fx, gy });
        if (d < bestDist)
        {
            bestDist = d;
            best = i;
        }
    }
    return best;
}

void StripOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    if (viewMode != viewEqRta) return;
    const auto plot = getPlotArea();
    draggedBand = hitTestBand(e.position, plot);
    if (draggedBand >= 0 && e.mods.isRightButtonDown())
    {
        static constexpr std::array<const char*, 4> enIds { NStrip::params::lfEnable, NStrip::params::lmfEnable, NStrip::params::hmfEnable, NStrip::params::hfEnable };
        const bool cur = getParamPlain(processor.getState(), enIds[draggedBand], 1.0f) > 0.5f;
        setParamNormalized(processor.getState(), enIds[draggedBand], cur ? 0.0f : 1.0f);
        draggedBand = -1;
    }
}

void StripOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (viewMode != viewEqRta || draggedBand < 0) return;
    const auto plot = getPlotArea();
    static constexpr std::array<const char*, 4> fIds { NStrip::params::lfFreq, NStrip::params::lmfFreq, NStrip::params::hmfFreq, NStrip::params::hfFreq };
    static constexpr std::array<const char*, 4> gIds { NStrip::params::lfGain, NStrip::params::lmfGain, NStrip::params::hmfGain, NStrip::params::hfGain };

    setParamNormalized(processor.getState(), fIds[draggedBand], xToFreq(e.position.x, plot));
    setParamNormalized(processor.getState(), gIds[draggedBand], yToDb(e.position.y, plot));
}

void StripOledDisplay::mouseUp(const juce::MouseEvent&)
{
    draggedBand = -1;
}

void StripOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (viewMode != viewEqRta) return;
    const int b = hitTestBand(e.position, getPlotArea());
    if (b >= 0)
    {
        static constexpr std::array<const char*, 4> gIds { NStrip::params::lfGain, NStrip::params::lmfGain, NStrip::params::hmfGain, NStrip::params::hfGain };
        setParamNormalized(processor.getState(), gIds[b], 0.0f);
    }
}

void StripOledDisplay::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (viewMode != viewEqRta) return;
    const int b = hitTestBand(e.position, getPlotArea());
    if (b == 1 || b == 2)
    {
        const char* qId = (b == 1) ? NStrip::params::lmfQ : NStrip::params::hmfQ;
        const float cur = getParamPlain(processor.getState(), qId, 1.0f);
        setParamNormalized(processor.getState(), qId, std::clamp(cur + wheel.deltaY * 1.2f, 0.4f, 4.0f));
    }
}

// ============================================================================
// Console Meter Bridge (Stereo IN, Comp GR, Gate GR, Stereo OUT)
// ============================================================================
void ConsoleMeterBridge::setMeters(const NStrip::MeterSnapshot& m)
{
    snap = m;
    peakInL  = std::max(m.inDbL,  peakInL  - 0.35f);
    peakInR  = std::max(m.inDbR,  peakInR  - 0.35f);
    peakOutL = std::max(m.outDbL, peakOutL - 0.35f);
    peakOutR = std::max(m.outDbR, peakOutR - 0.35f);
    repaint();
}

void ConsoleMeterBridge::drawLevelBar(juce::Graphics& g, juce::Rectangle<float> r, float levelDb, float peakDb)
{
    constexpr int segs = 22;
    const float segH = (r.getHeight() - (segs - 1) * 1.5f) / static_cast<float>(segs);
    const float norm = std::clamp((levelDb + 54.0f) / 60.0f, 0.0f, 1.0f);
    const int lit = static_cast<int>(std::round(norm * segs));
    const int peakSeg = static_cast<int>(std::round(std::clamp((peakDb + 54.0f) / 60.0f, 0.0f, 1.0f) * (segs - 1)));

    for (int i = 0; i < segs; ++i)
    {
        const float y = r.getBottom() - static_cast<float>(i + 1) * segH - static_cast<float>(i) * 1.5f;
        juce::Colour c = (i >= 19) ? kRedAlert : (i >= 15 ? kGold : kEmerald);
        const bool isLit = (i < lit) || (i == peakSeg && peakDb > -52.0f);
        g.setColour(isLit ? c : juce::Colour(0xff1a1f29));
        g.fillRoundedRectangle(r.getX(), y, r.getWidth(), segH, 1.0f);
    }
}

void ConsoleMeterBridge::drawGrBar(juce::Graphics& g, juce::Rectangle<float> r, float grDb, float maxGrDb, juce::Colour colour)
{
    constexpr int segs = 22;
    const float segH = (r.getHeight() - (segs - 1) * 1.5f) / static_cast<float>(segs);
    const int lit = static_cast<int>(std::round(std::clamp(grDb / maxGrDb, 0.0f, 1.0f) * segs));

    for (int i = 0; i < segs; ++i)
    {
        // Top-down gain reduction meter
        const float y = r.getY() + static_cast<float>(i) * (segH + 1.5f);
        g.setColour(i < lit ? colour : juce::Colour(0xff1a1f29));
        g.fillRoundedRectangle(r.getX(), y, r.getWidth(), segH, 1.0f);
    }
}

void ConsoleMeterBridge::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced(6.0f, 6.0f);
    const auto barArea = b.withTrimmedTop(14.0f).withTrimmedBottom(14.0f);

    const float gap = 2.5f;
    const float groupGap = 5.0f;
    const float totalW = barArea.getWidth();
    const float barW = (totalW - 3.0f * gap - 2.0f * groupGap) / 6.0f;

    float x = barArea.getX();
    drawLevelBar(g, { x, barArea.getY(), barW, barArea.getHeight() }, snap.inDbL, peakInL);
    x += barW + gap;
    drawLevelBar(g, { x, barArea.getY(), barW, barArea.getHeight() }, snap.inDbR, peakInR);
    x += barW + groupGap;

    drawGrBar(g, { x, barArea.getY(), barW, barArea.getHeight() }, snap.compGrDb, 24.0f, kAmber);
    x += barW + gap;
    drawGrBar(g, { x, barArea.getY(), barW, barArea.getHeight() }, snap.gateGrDb, 36.0f, kCyan);
    x += barW + groupGap;

    drawLevelBar(g, { x, barArea.getY(), barW, barArea.getHeight() }, snap.outDbL, peakOutL);
    x += barW + gap;
    drawLevelBar(g, { x, barArea.getY(), barW, barArea.getHeight() }, snap.outDbR, peakOutR);

    g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
    g.setColour(kTextMuted);
    const int lblY = static_cast<int>(barArea.getBottom()) + 2;
    const float grpW = barW * 2.0f + gap;
    g.drawText("IN",  static_cast<int>(barArea.getX()), lblY, static_cast<int>(grpW), 12, juce::Justification::centred);
    g.setColour(kAmber);
    g.drawText("GR",  static_cast<int>(barArea.getX() + grpW + groupGap), lblY, static_cast<int>(grpW), 12, juce::Justification::centred);
    g.setColour(kTextMuted);
    g.drawText("OUT", static_cast<int>(barArea.getX() + 2.0f * (grpW + groupGap)), lblY, static_cast<int>(grpW), 12, juce::Justification::centred);
}

// ============================================================================
// Main Editor
// ============================================================================
NStripAudioProcessorEditor::NStripAudioProcessorEditor(NStripAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& state = processor.getState();

    auto attachSlider = [&](juce::Slider& s, const char* id, const juce::String& accent, bool bipolar = false, double defVal = 0.0) {
        configureRotary(s, accent, bipolar, defVal);
        addAndMakeVisible(s);
        sliderAttachments.push_back(std::make_unique<SliderAttachment>(state, id, s));
    };

    auto attachToggle = [&](juce::ToggleButton& b, const char* id, const juce::String& accent = "eab354", bool solidOn = false) {
        b.getProperties().set("accent", accent);
        b.getProperties().set("solidOn", solidOn);
        addAndMakeVisible(b);
        buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, id, b));
    };

    // Header Bar
    powerBtn.getProperties().set("powerIcon", true);
    attachToggle(powerBtn, NStrip::params::stripIn, "eab354", true);

    for (auto* btn : { &prevPresetBtn, &nextPresetBtn, &savePresetBtn,
                       &slotABtn, &copyABBtn, &slotBBtn, &undoBtn, &redoBtn, &osBtn, &scaleBtn })
    {
        addAndMakeVisible(*btn);
    }
    addAndMakeVisible(presetDisplay);

    slotABtn.getProperties().set("solidOn", true);
    slotBBtn.getProperties().set("solidOn", true);

    prevPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    nextPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(1); };
    presetDisplay.onClick = [this]
    {
        if (!presetBrowser) return;
        if (presetBrowser->isOpen()) presetBrowser->close();
        else presetBrowser->open();
    };
    savePresetBtn.onClick = [this] { savePresetDialog(); };

    slotABtn.onClick  = [this] { processor.selectSlot(false); };
    slotBBtn.onClick  = [this] { processor.selectSlot(true); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    undoBtn.onClick   = [this] { processor.getUndoManager().undo(); };
    redoBtn.onClick   = [this] { processor.getUndoManager().redo(); };

    attachToggle(scListenBtn, NStrip::params::scListen, "f0a038", false);
    attachToggle(deltaBtn,    NStrip::params::delta,    "4ea8e8", false);
    attachToggle(clipBtn,     NStrip::params::softClip, "e05252", false);
    attachToggle(autoGainBtn, NStrip::params::autoGain, "42c288", false);

    osBtn.onClick = [this] {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NStrip::params::oversampling, 1.0f)));
        setParamNormalized(processor.getState(), NStrip::params::oversampling, static_cast<float>((cur + 1) % 4));
    };
    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };

    // OLED Display & View Mode Buttons
    oledDisplay = std::make_unique<StripOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    for (auto* b : { &oledEqBtn, &oledPreBtn, &oledDynBtn })
        addAndMakeVisible(*b);
    oledEqBtn.onClick  = [this] { oledDisplay->setViewMode(StripOledDisplay::viewEqRta); };
    oledPreBtn.onClick = [this] { oledDisplay->setViewMode(StripOledDisplay::viewPreamp); };
    oledDynBtn.onClick = [this] { oledDisplay->setViewMode(StripOledDisplay::viewDynamics); };

    // Module 1: Preamp
    attachToggle(preInBtn,       NStrip::params::preIn,       "eab354", false);
    attachToggle(preLineBtn,     NStrip::params::preMicLine,  "4ea8e8", false);
    attachToggle(preAutoTrimBtn, NStrip::params::preAutoTrim, "42c288", false);
    attachToggle(prePadBtn,      NStrip::params::prePad,      "e87b4a", false);
    attachToggle(prePhaseBtn,    NStrip::params::prePhase,    "e05252", false);

    for (int i = 0; i < NStrip::params::kPreModelCount; ++i)
    {
        preModelBtns[i].setButtonText(NStrip::params::kPreModelNames[static_cast<size_t>(i)]);
        preModelBtns[i].onClick = [this, i] { setParamNormalized(processor.getState(), NStrip::params::preModel, static_cast<float>(i)); };
        addAndMakeVisible(preModelBtns[i]);
    }
    preImpBtn.onClick = [this] {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NStrip::params::preImpedance, 1.0f)));
        setParamNormalized(processor.getState(), NStrip::params::preImpedance, static_cast<float>((cur + 1) % 4));
    };
    addAndMakeVisible(preImpBtn);

    attachSlider(preGainSlider,  NStrip::params::preGain,      "eab354", false, 12.0);
    attachSlider(preDriveSlider, NStrip::params::preDrive,     "e87b4a", false, 25.0);
    attachSlider(preHarmSlider,  NStrip::params::preHarmMorph, "4ea8e8", true,  0.0);

    // Routing & Master Bus
    attachToggle(eqPreDynBtn, NStrip::params::eqPreDyn,   "eab354", false);
    attachToggle(filtToScBtn, NStrip::params::filtToSc,   "4ea8e8", false);
    attachToggle(eqToScBtn,   NStrip::params::eqToSc,     "42c288", false);
    attachToggle(extScBtn,    NStrip::params::extSc,      "f0a038", false);
    attachToggle(msModeBtn,   NStrip::params::msMode,     "eab354", false);
    attachToggle(analogBtn,   NStrip::params::analogMode, "e87b4a", false);

    attachSlider(outGainSlider,   NStrip::params::outputGain,  "eab354", true,  0.0);
    attachSlider(outDriveSlider,  NStrip::params::outDrive,    "e87b4a", false, 12.0);
    attachSlider(widthSlider,     NStrip::params::stereoWidth, "4ea8e8", true,  100.0);
    attachSlider(globalMixSlider, NStrip::params::globalMix,   "42c288", false, 100.0);

    // Module 2: Input Filters
    attachToggle(hpfEnableBtn, NStrip::params::hpfEnable, "eab354", false);
    attachToggle(lpfEnableBtn, NStrip::params::lpfEnable, "eab354", false);
    hpfSlopeBtn.onClick = [this] {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NStrip::params::hpfSlope, 2.0f)));
        setParamNormalized(processor.getState(), NStrip::params::hpfSlope, static_cast<float>((cur + 1) % 4));
    };
    lpfSlopeBtn.onClick = [this] {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NStrip::params::lpfSlope, 1.0f)));
        setParamNormalized(processor.getState(), NStrip::params::lpfSlope, static_cast<float>((cur + 1) % 4));
    };
    addAndMakeVisible(hpfSlopeBtn);
    addAndMakeVisible(lpfSlopeBtn);
    attachSlider(hpfFreqSlider, NStrip::params::hpfFreq, "eab354", false, 30.0);
    attachSlider(lpfFreqSlider, NStrip::params::lpfFreq, "eab354", false, 20000.0);

    // Module 3: Compressor
    attachToggle(compInBtn,      NStrip::params::compIn,      "f0a038", false);
    attachToggle(compDetRmsBtn,  NStrip::params::compDetRms,  "4ea8e8", false);
    attachToggle(compFastBtn,    NStrip::params::compFastAtk, "e87b4a", false);
    attachToggle(compAutoRelBtn, NStrip::params::compAutoRel, "42c288", false);
    compScTiltBtn.onClick = [this] {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NStrip::params::compScTilt, 0.0f)));
        setParamNormalized(processor.getState(), NStrip::params::compScTilt, static_cast<float>((cur + 1) % NStrip::params::kScTiltCount));
    };
    addAndMakeVisible(compScTiltBtn);
    for (int i = 0; i < NStrip::params::kCompModeCount; ++i)
    {
        compModeBtns[i].setButtonText(NStrip::params::kCompModeNames[static_cast<size_t>(i)]);
        compModeBtns[i].getProperties().set("accent", "f0a038");
        compModeBtns[i].onClick = [this, i] { setParamNormalized(processor.getState(), NStrip::params::compMode, static_cast<float>(i)); };
        addAndMakeVisible(compModeBtns[i]);
    }
    attachSlider(compThreshSlider,  NStrip::params::compThresh,  "f0a038", false, -14.0);
    attachSlider(compRatioSlider,   NStrip::params::compRatio,   "f0a038", false, 4.0);
    attachSlider(compAttackSlider,  NStrip::params::compAttack,  "f0a038", false, 10.0);
    attachSlider(compReleaseSlider, NStrip::params::compRelease, "f0a038", false, 200.0);
    attachSlider(compKneeSlider,    NStrip::params::compKnee,    "eab354", false, 3.0);
    attachSlider(compMakeupSlider,  NStrip::params::compMakeup,  "eab354", false, 0.0);
    attachSlider(compScHpfSlider,   NStrip::params::compScHpf,   "4ea8e8", false, 20.0);
    attachSlider(compMixSlider,     NStrip::params::compMix,     "42c288", false, 100.0);

    // Module 4: Gate / Expander
    attachToggle(gateInBtn,  NStrip::params::gateIn,      "42b8d4", false);
    attachToggle(gateExpBtn, NStrip::params::gateExpMode, "4ea8e8", false);
    gateExpRatioBtn.getProperties().set("accent", "4ea8e8");
    gateExpRatioBtn.onClick = [this] {
        const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), NStrip::params::gateExpRatio, 0.0f)));
        setParamNormalized(processor.getState(), NStrip::params::gateExpRatio, static_cast<float>((cur + 1) % NStrip::params::kExpRatioCount));
    };
    addAndMakeVisible(gateExpRatioBtn);
    attachToggle(gateInvBtn, NStrip::params::gateInvert,  "e87b4a", false);
    attachSlider(gateThreshSlider,     NStrip::params::gateThresh,     "42b8d4", false, -42.0);
    attachSlider(gateRangeSlider,      NStrip::params::gateRange,      "42b8d4", false, 20.0);
    attachSlider(gateAttackSlider,     NStrip::params::gateAttack,     "42b8d4", false, 0.5);
    attachSlider(gateLookaheadSlider,  NStrip::params::gateLookahead,  "eab354", false, 0.0);
    attachSlider(gateHoldSlider,       NStrip::params::gateHold,       "42b8d4", false, 40.0);
    attachSlider(gateReleaseSlider,    NStrip::params::gateRelease,    "42b8d4", false, 250.0);
    attachSlider(gateHysteresisSlider, NStrip::params::gateHysteresis, "4ea8e8", false, 3.0);

    // Module 5: 4-Band Console EQ
    attachToggle(eqInBtn, NStrip::params::eqIn, "eab354", false);
    for (int i = 0; i < NStrip::params::kEqVoicingCount; ++i)
    {
        eqVoicingBtns[i].setButtonText(NStrip::params::kEqVoicingNames[static_cast<size_t>(i)]);
        eqVoicingBtns[i].onClick = [this, i] { setParamNormalized(processor.getState(), NStrip::params::eqVoicing, static_cast<float>(i)); };
        addAndMakeVisible(eqVoicingBtns[i]);
    }
    attachSlider(eqScaleSlider, NStrip::params::eqScale, "eab354", true,  100.0);
    attachSlider(eqAirSlider,   NStrip::params::eqAir,   "4ea8e8", false, 0.0);

    auto wirePlaceBtn = [&](juce::TextButton& btn, const char* id) {
        btn.onClick = [this, id] {
            const int cur = static_cast<int>(std::lround(getParamPlain(processor.getState(), id, 0.0f)));
            setParamNormalized(processor.getState(), id, static_cast<float>((cur + 1) % NStrip::params::kEqPlacementCount));
        };
        addAndMakeVisible(btn);
    };

    attachToggle(lfEnableBtn, NStrip::params::lfEnable, "e87b4a", false);
    attachToggle(lfBellBtn,   NStrip::params::lfBell,   "e87b4a", false);
    wirePlaceBtn(lfPlaceBtn,  NStrip::params::lfPlacement);
    attachSlider(lfGainSlider,      NStrip::params::lfGain,      "e87b4a", true,  0.0);
    attachSlider(lfFreqSlider,      NStrip::params::lfFreq,      "e87b4a", false, 80.0);
    attachSlider(lfDynThreshSlider, NStrip::params::lfDynThresh, "f0a038", false, -18.0);
    attachSlider(lfDynRangeSlider,  NStrip::params::lfDynRange,  "42c288", true,  0.0);

    attachToggle(lmfEnableBtn, NStrip::params::lmfEnable, "4ea8e8", false);
    wirePlaceBtn(lmfPlaceBtn,  NStrip::params::lmfPlacement);
    attachSlider(lmfGainSlider,      NStrip::params::lmfGain,      "4ea8e8", true,  0.0);
    attachSlider(lmfFreqSlider,      NStrip::params::lmfFreq,      "4ea8e8", false, 500.0);
    attachSlider(lmfQSlider,         NStrip::params::lmfQ,         "4ea8e8", false, 1.0);
    attachSlider(lmfDynThreshSlider, NStrip::params::lmfDynThresh, "f0a038", false, -18.0);
    attachSlider(lmfDynRangeSlider,  NStrip::params::lmfDynRange,  "42c288", true,  0.0);

    attachToggle(hmfEnableBtn, NStrip::params::hmfEnable, "42c288", false);
    wirePlaceBtn(hmfPlaceBtn,  NStrip::params::hmfPlacement);
    attachSlider(hmfGainSlider,      NStrip::params::hmfGain,      "42c288", true,  0.0);
    attachSlider(hmfFreqSlider,      NStrip::params::hmfFreq,      "42c288", false, 2500.0);
    attachSlider(hmfQSlider,         NStrip::params::hmfQ,         "42c288", false, 1.0);
    attachSlider(hmfDynThreshSlider, NStrip::params::hmfDynThresh, "f0a038", false, -18.0);
    attachSlider(hmfDynRangeSlider,  NStrip::params::hmfDynRange,  "42c288", true,  0.0);

    attachToggle(hfEnableBtn, NStrip::params::hfEnable, "eab354", false);
    attachToggle(hfBellBtn,   NStrip::params::hfBell,   "eab354", false);
    wirePlaceBtn(hfPlaceBtn,  NStrip::params::hfPlacement);
    attachSlider(hfGainSlider,      NStrip::params::hfGain,      "eab354", true,  0.0);
    attachSlider(hfFreqSlider,      NStrip::params::hfFreq,      "eab354", false, 8000.0);
    attachSlider(hfDynThreshSlider, NStrip::params::hfDynThresh, "f0a038", false, -18.0);
    attachSlider(hfDynRangeSlider,  NStrip::params::hfDynRange,  "42c288", true,  0.0);

    // Unified Overlay Preset Browser (added last so it renders on top)
    {
        nbundle::PresetBrowser::Adapter adapter;
        adapter.pluginName = "nStrip";
        adapter.filePatterns = "*.nstrippreset;*.xml";
        adapter.getUserDirectory = [] { return getUserPresetDir(); };
        adapter.listPresets = []
        {
            std::vector<nbundle::PresetEntry> entries;
            const auto& factory = NStrip::presets::kFactoryPresets;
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
                auto files = userDir.findChildFiles(juce::File::findFiles, true, "*.nstrippreset;*.xml");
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
            statusOut = "Invalid nStrip preset file.";
            return false;
        };
        adapter.onPresetChanged = [this] { updatePresetDisplay(); };

        presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
        addChildComponent(*presetBrowser);
    }

    const float savedScale = nbundle::loadSavedUiScale("nStrip", 1.0f);
    setSize(kBaseWidth, kBaseHeight);
    applyUiScale(nbundle::nearestScaleIndex(savedScale, kUiScales), false);
    refreshControlStates();
    startTimerHz(30);
}

NStripAudioProcessorEditor::~NStripAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void NStripAudioProcessorEditor::configureRotary(juce::Slider& s, const juce::String& accentHex, bool bipolar, double defaultVal)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setDoubleClickReturnValue(true, defaultVal);
    s.getProperties().set("accent", accentHex);
    s.getProperties().set("bipolar", bipolar);
}

void NStripAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float sc = kUiScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(sc);
    if (persist)
        nbundle::saveUiScale("nStrip", sc);
}

juce::File NStripAudioProcessorEditor::getUserPresetDir()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("nBundle Audio")
        .getChildFile("nStrip")
        .getChildFile("Presets");
}

void NStripAudioProcessorEditor::savePresetDialog()
{
    auto dir = getUserPresetDir();
    dir.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser>("Save nStrip Preset", dir, "*.nstrippreset");
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc)
                             {
                                 auto f = fc.getResult();
                                 if (f != juce::File())
                                 {
                                     if (!f.hasFileExtension(".nstrippreset"))
                                         f = f.withFileExtension(".nstrippreset");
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

void NStripAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    juce::String cat;
    if (!isUser)
    {
        const int idx = processor.getCurrentProgram();
        if (idx >= 0 && idx < static_cast<int>(NStrip::presets::kFactoryPresets.size()))
            cat = nbundle::cleanCategoryName(NStrip::presets::kFactoryPresets[static_cast<size_t>(idx)].category);
    }
    presetDisplay.setContent(isUser ? "USER" : "FACTORY", processor.getCurrentPresetName(), cat, kGold);
}

void NStripAudioProcessorEditor::refreshControlStates()
{
    auto& state = processor.getState();

    updatePresetDisplay();
    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);

    const int osIdx = std::clamp(static_cast<int>(std::lround(getParamPlain(state, NStrip::params::oversampling, 1.0f))), 0, 3);
    osBtn.setButtonText(NStrip::params::kOversamplingNames[static_cast<size_t>(osIdx)]);

    const int preM = std::clamp(static_cast<int>(std::lround(getParamPlain(state, NStrip::params::preModel, 0.0f))), 0, NStrip::params::kPreModelCount - 1);
    for (int i = 0; i < NStrip::params::kPreModelCount; ++i)
        preModelBtns[i].setToggleState(i == preM, juce::dontSendNotification);

    const int impIdx = std::clamp(static_cast<int>(std::lround(getParamPlain(state, NStrip::params::preImpedance, 1.0f))), 0, 3);
    preImpBtn.setButtonText(NStrip::params::kImpedanceNames[static_cast<size_t>(impIdx)]);
    preLineBtn.setButtonText(preLineBtn.getToggleState() ? "LINE" : "MIC");

    const int hpfSl = std::clamp(static_cast<int>(std::lround(getParamPlain(state, NStrip::params::hpfSlope, 2.0f))), 0, 3);
    hpfSlopeBtn.setButtonText(NStrip::params::kSlopeNames[static_cast<size_t>(hpfSl)]);
    const int lpfSl = std::clamp(static_cast<int>(std::lround(getParamPlain(state, NStrip::params::lpfSlope, 1.0f))), 0, 3);
    lpfSlopeBtn.setButtonText(NStrip::params::kSlopeNames[static_cast<size_t>(lpfSl)]);

    const int compM = std::clamp(static_cast<int>(std::lround(getParamPlain(state, NStrip::params::compMode, 0.0f))), 0, NStrip::params::kCompModeCount - 1);
    for (int i = 0; i < NStrip::params::kCompModeCount; ++i)
        compModeBtns[i].setToggleState(i == compM, juce::dontSendNotification);
    compDetRmsBtn.setButtonText(compDetRmsBtn.getToggleState() ? "RMS" : "PEAK");
    const int scTilt = std::clamp(static_cast<int>(std::lround(getParamPlain(state, NStrip::params::compScTilt, 0.0f))), 0, NStrip::params::kScTiltCount - 1);
    compScTiltBtn.setButtonText(NStrip::params::kScTiltNames[static_cast<size_t>(scTilt)]);
    compScTiltBtn.setToggleState(scTilt > 0, juce::dontSendNotification);

    const bool expOn = gateExpBtn.getToggleState();
    gateExpBtn.setButtonText(expOn ? "EXP" : "GATE");
    const int expRat = std::clamp(static_cast<int>(std::lround(getParamPlain(state, NStrip::params::gateExpRatio, 0.0f))), 0, NStrip::params::kExpRatioCount - 1);
    gateExpRatioBtn.setButtonText(NStrip::params::kExpRatioNames[static_cast<size_t>(expRat)]);
    gateExpRatioBtn.setToggleState(expOn && expRat > 0, juce::dontSendNotification);
    gateExpRatioBtn.setAlpha(expOn ? 1.0f : 0.45f);

    const int eqV = std::clamp(static_cast<int>(std::lround(getParamPlain(state, NStrip::params::eqVoicing, 0.0f))), 0, NStrip::params::kEqVoicingCount - 1);
    for (int i = 0; i < NStrip::params::kEqVoicingCount; ++i)
        eqVoicingBtns[i].setToggleState(i == eqV, juce::dontSendNotification);

    auto refreshPlace = [&](juce::TextButton& btn, const char* id) {
        const int pl = std::clamp(static_cast<int>(std::lround(getParamPlain(state, id, 0.0f))), 0, NStrip::params::kEqPlacementCount - 1);
        btn.setButtonText(NStrip::params::kEqPlacementNames[static_cast<size_t>(pl)]);
        btn.getProperties().set("accent", pl == 1 ? "eab354" : "4ea8e8");
        btn.setToggleState(pl > 0, juce::dontSendNotification);
    };
    refreshPlace(lfPlaceBtn,  NStrip::params::lfPlacement);
    refreshPlace(lmfPlaceBtn, NStrip::params::lmfPlacement);
    refreshPlace(hmfPlaceBtn, NStrip::params::hmfPlacement);
    refreshPlace(hfPlaceBtn,  NStrip::params::hfPlacement);

    const auto vm = oledDisplay->getViewMode();
    oledEqBtn.setToggleState(vm == StripOledDisplay::viewEqRta, juce::dontSendNotification);
    oledPreBtn.setToggleState(vm == StripOledDisplay::viewPreamp, juce::dontSendNotification);
    oledDynBtn.setToggleState(vm == StripOledDisplay::viewDynamics, juce::dontSendNotification);
}

void NStripAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeters();
    oledDisplay->updateData(currentMeters);
    meterBridge.setMeters(currentMeters);
    refreshControlStates();
    repaint();
}

void NStripAudioProcessorEditor::resized()
{
    // Header Bar (y: 0..48)
    powerBtn.setBounds(108, 11, 28, 26);
    prevPresetBtn.setBounds(146, 11, 24, 26);
    presetDisplay.setBounds(174, 11, 276, 26);
    nextPresetBtn.setBounds(454, 11, 24, 26);
    savePresetBtn.setBounds(486, 11, 48, 26);
    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseWidth, kBaseHeight);

    slotABtn.setBounds(546, 11, 26, 26);
    copyABBtn.setBounds(575, 11, 22, 26);
    slotBBtn.setBounds(600, 11, 26, 26);
    undoBtn.setBounds(636, 11, 48, 26);
    redoBtn.setBounds(688, 11, 48, 26);

    scListenBtn.setBounds(752, 11, 74, 26);
    deltaBtn.setBounds(832, 11, 56, 26);
    clipBtn.setBounds(894, 11, 52, 26);
    autoGainBtn.setBounds(952, 11, 54, 26);
    osBtn.setBounds(1012, 11, 44, 26);
    scaleBtn.setBounds(1062, 11, 56, 26);

    // Upper Deck (y: 56..278, h: 222)
    preampCard  = { 12,  56, 330, 222 };
    oledCard    = { 350, 56, 496, 222 };
    routingCard = { 854, 56, 220, 222 };
    meterCard   = { 1082, 56, 86, 222 };

    // Preamp Card internals (w: 330, h: 222)
    preInBtn.setBounds(preampCard.getRight() - 94, preampCard.getY() + 7, 38, 20);
    preLineBtn.setBounds(preampCard.getRight() - 52, preampCard.getY() + 7, 44, 20);

    {
        const int bw = (preampCard.getWidth() - 32) / 5;
        for (int i = 0; i < NStrip::params::kPreModelCount; ++i)
            preModelBtns[i].setBounds(preampCard.getX() + 8 + i * (bw + 4), preampCard.getY() + 33, bw, 20);
    }

    preGainSlider.setBounds(preampCard.getX() + 26, preampCard.getY() + 72, 58, 58);
    preDriveSlider.setBounds(preampCard.getCentreX() - 29, preampCard.getY() + 72, 58, 58);
    preHarmSlider.setBounds(preampCard.getRight() - 84, preampCard.getY() + 72, 58, 58);

    // Compact utility row below the 3 preamp knobs
    {
        const int uy = preampCard.getY() + 150;
        preImpBtn.setBounds(preampCard.getX() + 10, uy, 76, 20);
        preAutoTrimBtn.setBounds(preampCard.getX() + 92, uy, 76, 20);
        prePadBtn.setBounds(preampCard.getX() + 174, uy, 68, 20);
        prePhaseBtn.setBounds(preampCard.getX() + 248, uy, 72, 20);
    }

    // OLED Display & Mode Tabs
    oledDisplay->setBounds(oledCard);
    oledEqBtn.setBounds(oledCard.getRight() - 178, oledCard.getY() + 4, 62, 18);
    oledPreBtn.setBounds(oledCard.getRight() - 112, oledCard.getY() + 4, 58, 18);
    oledDynBtn.setBounds(oledCard.getRight() - 50, oledCard.getY() + 4, 42, 18);

    // Routing & Master Bus Card
    {
        const int rx = routingCard.getX() + 10;
        const int rw = 96;
        eqPreDynBtn.setBounds(rx, routingCard.getY() + 30, rw, 20);
        filtToScBtn.setBounds(rx + rw + 8, routingCard.getY() + 30, rw, 20);
        eqToScBtn.setBounds(rx, routingCard.getY() + 54, rw, 20);
        extScBtn.setBounds(rx + rw + 8, routingCard.getY() + 54, rw, 20);
        msModeBtn.setBounds(rx, routingCard.getY() + 78, rw, 20);
        analogBtn.setBounds(rx + rw + 8, routingCard.getY() + 78, rw, 20);

        outGainSlider.setBounds(rx + 20, routingCard.getY() + 114, 52, 52);
        outDriveSlider.setBounds(rx + rw + 28, routingCard.getY() + 114, 52, 52);
        widthSlider.setBounds(rx + 20, routingCard.getY() + 180 - 26, 48, 48); // wait, let's fit cleanly!
        // Let's lay out 4 knobs in a single crisp row or 2x2 with exact vertical room:
        // Card bottom is 278. Buttons end at y = 56 + 98 = 154. Remaining height = 124px!
        // A single row of 4 knobs (46px each) inside 220px width = 4*46 + 3*8 = 208px! Super clean!
        const int ky = routingCard.getY() + 124;
        const int kw = 46;
        outGainSlider.setBounds(routingCard.getX() + 8, ky, kw, kw);
        outDriveSlider.setBounds(routingCard.getX() + 60, ky, kw, kw);
        widthSlider.setBounds(routingCard.getX() + 112, ky, kw, kw);
        globalMixSlider.setBounds(routingCard.getX() + 164, ky, kw, kw);
    }

    meterBridge.setBounds(meterCard);

    // Middle Deck (y: 286..478, h: 192)
    filterCard = { 12,  286, 212, 192 };
    compCard   = { 232, 286, 524, 192 };
    gateCard   = { 764, 286, 404, 192 };

    // Filter Card internals
    hpfEnableBtn.setBounds(filterCard.getX() + 10, filterCard.getY() + 34, 48, 22);
    hpfSlopeBtn.setBounds(filterCard.getX() + 62, filterCard.getY() + 34, 52, 22);
    hpfFreqSlider.setBounds(filterCard.getRight() - 78, filterCard.getY() + 24, 54, 54);

    lpfEnableBtn.setBounds(filterCard.getX() + 10, filterCard.getY() + 122, 48, 22);
    lpfSlopeBtn.setBounds(filterCard.getX() + 62, filterCard.getY() + 122, 52, 22);
    lpfFreqSlider.setBounds(filterCard.getRight() - 78, filterCard.getY() + 114, 54, 54);

    // Compressor Card internals (w: 524, h: 192)
    compInBtn.setBounds(compCard.getX() + 56, compCard.getY() + 7, 32, 20);
    for (int i = 0; i < NStrip::params::kCompModeCount; ++i)
        compModeBtns[i].setBounds(compCard.getX() + 92 + i * 55, compCard.getY() + 7, 52, 20);
    compDetRmsBtn.setBounds(compCard.getX() + 314, compCard.getY() + 7, 42, 20);
    compScTiltBtn.setBounds(compCard.getX() + 359, compCard.getY() + 7, 56, 20);
    compFastBtn.setBounds(compCard.getX() + 418, compCard.getY() + 7, 46, 20);
    compAutoRelBtn.setBounds(compCard.getX() + 467, compCard.getY() + 7, 48, 20);

    {
        const int colW = compCard.getWidth() / 4;
        const int r1y = compCard.getY() + 44;
        const int r2y = compCard.getY() + 122;
        const int ks = 50;
        auto place = [&](juce::Slider& s, int col, int y) {
            const int cx = compCard.getX() + col * colW + colW / 2;
            s.setBounds(cx - ks / 2, y, ks, ks);
        };
        place(compThreshSlider,  0, r1y);
        place(compRatioSlider,   1, r1y);
        place(compAttackSlider,  2, r1y);
        place(compReleaseSlider, 3, r1y);

        place(compKneeSlider,    0, r2y);
        place(compMakeupSlider,  1, r2y);
        place(compScHpfSlider,   2, r2y);
        place(compMixSlider,     3, r2y);
    }

    // Gate / Expander Card internals (w: 404, h: 192)
    gateInBtn.setBounds(gateCard.getX() + 104, gateCard.getY() + 7, 34, 20);
    gateExpBtn.setBounds(gateCard.getRight() - 160, gateCard.getY() + 7, 48, 20);
    gateExpRatioBtn.setBounds(gateCard.getRight() - 108, gateCard.getY() + 7, 44, 20);
    gateInvBtn.setBounds(gateCard.getRight() - 60, gateCard.getY() + 7, 50, 20);

    {
        const int colW = gateCard.getWidth() / 4;
        const int r1y = gateCard.getY() + 44;
        const int r2y = gateCard.getY() + 122;
        const int ks = 48;
        auto place = [&](juce::Slider& s, int col, int y) {
            const int cx = gateCard.getX() + col * colW + colW / 2;
            s.setBounds(cx - ks / 2, y, ks, ks);
        };
        place(gateThreshSlider,     0, r1y);
        place(gateRangeSlider,      1, r1y);
        place(gateAttackSlider,     2, r1y);
        place(gateLookaheadSlider,  3, r1y);
        place(gateHoldSlider,       0, r2y);
        place(gateReleaseSlider,    1, r2y);
        place(gateHysteresisSlider, 2, r2y);
    }

    // Bottom Deck (y: 486..708, h: 222) — 4-Band Console EQ
    eqMasterCard = { 12, 486, 136, 222 };
    const int eqStartX = 156;
    const int bandW = 247;
    for (int i = 0; i < 4; ++i)
        eqBandCards[i] = { eqStartX + i * (bandW + 8), 486, bandW, 222 };

    // EQ Master Card (w: 136, h: 222)
    eqInBtn.setBounds(eqMasterCard.getRight() - 40, eqMasterCard.getY() + 8, 32, 20);
    {
        const int ex = eqMasterCard.getX() + 8;
        const int bw = 58;
        eqVoicingBtns[0].setBounds(ex,          eqMasterCard.getY() + 36, bw, 20);
        eqVoicingBtns[1].setBounds(ex + bw + 4, eqMasterCard.getY() + 36, bw, 20);
        eqVoicingBtns[2].setBounds(ex,          eqMasterCard.getY() + 60, bw, 20);
        eqVoicingBtns[3].setBounds(ex + bw + 4, eqMasterCard.getY() + 60, bw, 20);
        eqVoicingBtns[4].setBounds(ex,          eqMasterCard.getY() + 84, bw * 2 + 4, 20);
    }
    eqScaleSlider.setBounds(eqMasterCard.getX() + 12, eqMasterCard.getY() + 138, 48, 48);
    eqAirSlider.setBounds(eqMasterCard.getRight() - 60, eqMasterCard.getY() + 138, 48, 48);

    // LF Band Card
    lfPlaceBtn.setBounds(eqBandCards[0].getRight() - 134, eqBandCards[0].getY() + 8, 34, 20);
    lfEnableBtn.setBounds(eqBandCards[0].getRight() - 94, eqBandCards[0].getY() + 8, 38, 20);
    lfBellBtn.setBounds(eqBandCards[0].getRight() - 50, eqBandCards[0].getY() + 8, 42, 20);
    lfGainSlider.setBounds(eqBandCards[0].getX() + 42, eqBandCards[0].getY() + 46, 56, 56);
    lfFreqSlider.setBounds(eqBandCards[0].getRight() - 98, eqBandCards[0].getY() + 46, 56, 56);
    lfDynThreshSlider.setBounds(eqBandCards[0].getX() + 50, eqBandCards[0].getY() + 154, 42, 42);
    lfDynRangeSlider.setBounds(eqBandCards[0].getRight() - 92, eqBandCards[0].getY() + 154, 42, 42);

    // LMF Band Card
    lmfPlaceBtn.setBounds(eqBandCards[1].getRight() - 88, eqBandCards[1].getY() + 8, 34, 20);
    lmfEnableBtn.setBounds(eqBandCards[1].getRight() - 48, eqBandCards[1].getY() + 8, 40, 20);
    lmfGainSlider.setBounds(eqBandCards[1].getX() + 18, eqBandCards[1].getY() + 48, 54, 54);
    lmfFreqSlider.setBounds(eqBandCards[1].getCentreX() - 27, eqBandCards[1].getY() + 48, 54, 54);
    lmfQSlider.setBounds(eqBandCards[1].getRight() - 72, eqBandCards[1].getY() + 48, 54, 54);
    lmfDynThreshSlider.setBounds(eqBandCards[1].getX() + 50, eqBandCards[1].getY() + 154, 42, 42);
    lmfDynRangeSlider.setBounds(eqBandCards[1].getRight() - 92, eqBandCards[1].getY() + 154, 42, 42);

    // HMF Band Card
    hmfPlaceBtn.setBounds(eqBandCards[2].getRight() - 88, eqBandCards[2].getY() + 8, 34, 20);
    hmfEnableBtn.setBounds(eqBandCards[2].getRight() - 48, eqBandCards[2].getY() + 8, 40, 20);
    hmfGainSlider.setBounds(eqBandCards[2].getX() + 18, eqBandCards[2].getY() + 48, 54, 54);
    hmfFreqSlider.setBounds(eqBandCards[2].getCentreX() - 27, eqBandCards[2].getY() + 48, 54, 54);
    hmfQSlider.setBounds(eqBandCards[2].getRight() - 72, eqBandCards[2].getY() + 48, 54, 54);
    hmfDynThreshSlider.setBounds(eqBandCards[2].getX() + 50, eqBandCards[2].getY() + 154, 42, 42);
    hmfDynRangeSlider.setBounds(eqBandCards[2].getRight() - 92, eqBandCards[2].getY() + 154, 42, 42);

    // HF Band Card
    hfPlaceBtn.setBounds(eqBandCards[3].getRight() - 134, eqBandCards[3].getY() + 8, 34, 20);
    hfEnableBtn.setBounds(eqBandCards[3].getRight() - 94, eqBandCards[3].getY() + 8, 38, 20);
    hfBellBtn.setBounds(eqBandCards[3].getRight() - 50, eqBandCards[3].getY() + 8, 42, 20);
    hfGainSlider.setBounds(eqBandCards[3].getX() + 42, eqBandCards[3].getY() + 46, 56, 56);
    hfFreqSlider.setBounds(eqBandCards[3].getRight() - 98, eqBandCards[3].getY() + 46, 56, 56);
    hfDynThreshSlider.setBounds(eqBandCards[3].getX() + 50, eqBandCards[3].getY() + 154, 42, 42);
    hfDynRangeSlider.setBounds(eqBandCards[3].getRight() - 92, eqBandCards[3].getY() + 154, 42, 42);
}

void NStripAudioProcessorEditor::drawCard(juce::Graphics& g, juce::Rectangle<int> area,
                                          const juce::String& title, juce::Colour topAccent)
{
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
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.setColour(kTextMuted);
        g.drawText(title, area.getX() + 10, area.getY() + 8, 180, 16, juce::Justification::centredLeft);
    }
}

void NStripAudioProcessorEditor::drawKnobReadout(juce::Graphics& g, const juce::Slider& s,
                                                 const juce::String& label, const juce::String& valueText)
{
    const auto r = s.getBounds();
    g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
    g.setColour(kTextMuted);
    g.drawText(label, r.getX() - 14, r.getY() - 14, r.getWidth() + 28, 13, juce::Justification::centred);

    g.setFont(juce::FontOptions(10.0f));
    g.setColour(kTextMain);
    g.drawText(valueText, r.getX() - 14, r.getBottom() + 1, r.getWidth() + 28, 14, juce::Justification::centred);
}

void NStripAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(kBgObsidian);

    // Header separator
    g.setColour(juce::Colour(0xff1b202b));
    g.drawHorizontalLine(48, 0.0f, static_cast<float>(kBaseWidth));

    // Brand Title
    g.setFont(juce::FontOptions(19.0f, juce::Font::bold));
    g.setColour(kTextMain);
    g.drawText("nStrip", 14, 6, 90, 22, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
    g.setColour(kGold);
    g.drawText("CONSOLE STRIP", 15, 29, 90, 12, juce::Justification::centredLeft);

    // Cards
    drawCard(g, preampCard,  "PREAMP | NICKEL XFMR", kGold);
    drawCard(g, routingCard, "ROUTING & MASTER");
    drawCard(g, meterCard,   "");
    drawCard(g, filterCard,  "INPUT FILTERS");
    drawCard(g, compCard,    "COMP", kAmber);
    drawCard(g, gateCard,    "GATE / EXP", kCyan);
    drawCard(g, eqMasterCard, "EQ STAGE");

    drawCard(g, eqBandCards[0], "LF",  kCoral);
    drawCard(g, eqBandCards[1], "LMF", kSky);
    drawCard(g, eqBandCards[2], "HMF", kEmerald);
    drawCard(g, eqBandCards[3], "HF",  kGold);

    // Dynamic EQ Sub-Panels + Live Bipolar Activity Bars inside each EQ Band Card
    for (int b = 0; b < 4; ++b)
    {
        const auto& card = eqBandCards[static_cast<size_t>(b)];
        const auto sub = juce::Rectangle<float>(static_cast<float>(card.getX() + 8),
                                                static_cast<float>(card.getY() + 122),
                                                static_cast<float>(card.getWidth() - 16), 92.0f);
        g.setColour(juce::Colour(0xff0f131a));
        g.fillRoundedRectangle(sub, 5.0f);
        g.setColour(kCardBorder.withAlpha(0.85f));
        g.drawRoundedRectangle(sub.reduced(0.5f), 5.0f, 1.0f);

        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        g.setColour(kTextMuted);
        g.drawText("DYNAMIC EQ", static_cast<int>(sub.getX()) + 8, static_cast<int>(sub.getY()) + 4, 80, 12,
                   juce::Justification::centredLeft);

        const auto bar = juce::Rectangle<float>(sub.getRight() - 116.0f, sub.getY() + 7.5f, 108.0f, 5.0f);
        g.setColour(juce::Colour(0xff191e28));
        g.fillRoundedRectangle(bar, 2.5f);

        const float midX = bar.getCentreX();
        g.setColour(kCardBorder);
        g.drawVerticalLine(juce::roundToInt(midX), bar.getY(), bar.getBottom());

        const float dynDb = currentMeters.eqDynGainDb[static_cast<size_t>(b)];
        const float norm = std::clamp(dynDb / 12.0f, -1.0f, 1.0f);
        if (std::abs(norm) > 0.01f)
        {
            const float halfW = bar.getWidth() * 0.5f;
            const float w = std::abs(norm) * halfW;
            g.setColour(norm < 0.0f ? kAmber : kEmerald);
            g.fillRoundedRectangle(norm < 0.0f ? (midX - w) : midX, bar.getY(), w, bar.getHeight(), 2.0f);
        }
    }

    // Preamp Live Saturation LED Bar at bottom of preampCard
    {
        const auto bar = juce::Rectangle<float>(static_cast<float>(preampCard.getX() + 12),
                                                static_cast<float>(preampCard.getBottom() - 24),
                                                static_cast<float>(preampCard.getWidth() - 24), 10.0f);
        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        g.setColour(kTextMuted);
        g.drawText("XFMR / DISCRETE SATURATION", static_cast<int>(bar.getX()), static_cast<int>(bar.getY()) - 14, 180, 12, juce::Justification::centredLeft);
        g.setColour(kGold);
        g.drawText(juce::String(static_cast<int>(currentMeters.preampSatPct)) + "%",
                   static_cast<int>(bar.getRight() - 44), static_cast<int>(bar.getY()) - 14, 44, 12, juce::Justification::centredRight);

        constexpr int segs = 24;
        const float sw = (bar.getWidth() - (segs - 1) * 2.0f) / static_cast<float>(segs);
        const int lit = static_cast<int>(std::round(std::clamp(currentMeters.preampSatPct / 100.0f, 0.0f, 1.0f) * segs));
        for (int i = 0; i < segs; ++i)
        {
            const float x = bar.getX() + static_cast<float>(i) * (sw + 2.0f);
            juce::Colour c = (i >= 19) ? kRedAlert : (i >= 13 ? kCoral : kGold);
            g.setColour(i < lit ? c : juce::Colour(0xff1b202b));
            g.fillRoundedRectangle(x, bar.getY(), sw, bar.getHeight(), 1.5f);
        }
    }

    // Gate GR Mini-Meter in the 8th slot of Gate Card (bottom-right)
    {
        const int colW = gateCard.getWidth() / 4;
        const int gx = gateCard.getX() + 3 * colW + 10;
        const int gy = gateCard.getY() + 122;
        const int gw = colW - 20;
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.setColour(kTextMuted);
        g.drawText("GATE ATTEN", gx, gy - 14, gw, 13, juce::Justification::centred);

        const auto bar = juce::Rectangle<float>(static_cast<float>(gx), static_cast<float>(gy + 16), static_cast<float>(gw), 14.0f);
        g.setColour(juce::Colour(0xff1a1f29));
        g.fillRoundedRectangle(bar, 3.0f);
        const float frac = std::clamp(currentMeters.gateGrDb / 40.0f, 0.0f, 1.0f);
        if (frac > 0.01f)
        {
            g.setColour(kCyan);
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * frac), 3.0f);
        }
        g.setFont(juce::FontOptions(10.0f));
        g.setColour(kCyan);
        g.drawText("-" + juce::String(currentMeters.gateGrDb, 1) + " dB", gx, gy + 35, gw, 14, juce::Justification::centred);
    }

    // Knob Readouts
    drawKnobReadout(g, preGainSlider,  "PRE GAIN", fmtDb(preGainSlider.getValue()));
    drawKnobReadout(g, preDriveSlider, "DRIVE",    fmtPct(preDriveSlider.getValue()));
    {
        const int hm = static_cast<int>(std::round(preHarmSlider.getValue()));
        const juce::String hmTxt = (hm == 0) ? "BAL" : (hm < 0 ? ("H2 " + juce::String(-hm) + "%") : ("H3 " + juce::String(hm) + "%"));
        drawKnobReadout(g, preHarmSlider, "H2 / H3", hmTxt);
    }

    drawKnobReadout(g, outGainSlider,   "OUT",   fmtDb(outGainSlider.getValue()));
    drawKnobReadout(g, outDriveSlider,  "BUS",   fmtPct(outDriveSlider.getValue()));
    drawKnobReadout(g, widthSlider,     "WIDTH", fmtPct(widthSlider.getValue()));
    drawKnobReadout(g, globalMixSlider, "MIX",   fmtPct(globalMixSlider.getValue()));

    drawKnobReadout(g, hpfFreqSlider, "HPF FREQ", fmtFreq(hpfFreqSlider.getValue()));
    drawKnobReadout(g, lpfFreqSlider, "LPF FREQ", fmtFreq(lpfFreqSlider.getValue()));

    drawKnobReadout(g, compThreshSlider,  "THRESH",  fmtDb(compThreshSlider.getValue(), false));
    drawKnobReadout(g, compRatioSlider,   "RATIO",   fmtRatio(compRatioSlider.getValue()));
    drawKnobReadout(g, compAttackSlider,  "ATTACK",  compFastBtn.getToggleState() ? "0.35 ms" : fmtMs(compAttackSlider.getValue()));
    drawKnobReadout(g, compReleaseSlider, "RELEASE", compAutoRelBtn.getToggleState() ? "AUTO" : fmtMs(compReleaseSlider.getValue()));
    drawKnobReadout(g, compKneeSlider,    "KNEE",    fmtDb(compKneeSlider.getValue(), false));
    drawKnobReadout(g, compMakeupSlider,  "MAKEUP",  fmtDb(compMakeupSlider.getValue()));
    drawKnobReadout(g, compScHpfSlider,   "SC HPF",  fmtFreq(compScHpfSlider.getValue()));
    drawKnobReadout(g, compMixSlider,     "MIX",     fmtPct(compMixSlider.getValue()));

    drawKnobReadout(g, gateThreshSlider,     "THRESH",  fmtDb(gateThreshSlider.getValue(), false));
    drawKnobReadout(g, gateRangeSlider,      "RANGE",   fmtDb(gateRangeSlider.getValue(), false));
    drawKnobReadout(g, gateAttackSlider,     "ATTACK",  fmtMs(gateAttackSlider.getValue()));
    drawKnobReadout(g, gateLookaheadSlider,  "LOOKAH",  fmtMs(gateLookaheadSlider.getValue()));
    drawKnobReadout(g, gateHoldSlider,       "HOLD",    fmtMs(gateHoldSlider.getValue()));
    drawKnobReadout(g, gateReleaseSlider,    "RELEASE", fmtMs(gateReleaseSlider.getValue()));
    drawKnobReadout(g, gateHysteresisSlider, "HYST",    fmtDb(gateHysteresisSlider.getValue(), false));

    drawKnobReadout(g, eqScaleSlider, "SCALE", fmtPct(eqScaleSlider.getValue()));
    drawKnobReadout(g, eqAirSlider,   "AIR",   fmtDb(eqAirSlider.getValue()));

    drawKnobReadout(g, lfGainSlider,      "GAIN",   fmtDb(lfGainSlider.getValue()));
    drawKnobReadout(g, lfFreqSlider,      "FREQ",   fmtFreq(lfFreqSlider.getValue()));
    drawKnobReadout(g, lfDynThreshSlider, "THRESH", fmtDb(lfDynThreshSlider.getValue(), false));
    drawKnobReadout(g, lfDynRangeSlider,  "RANGE",  fmtDb(lfDynRangeSlider.getValue()));

    drawKnobReadout(g, lmfGainSlider,      "GAIN",   fmtDb(lmfGainSlider.getValue()));
    drawKnobReadout(g, lmfFreqSlider,      "FREQ",   fmtFreq(lmfFreqSlider.getValue()));
    drawKnobReadout(g, lmfQSlider,         "Q",      fmtQ(lmfQSlider.getValue()));
    drawKnobReadout(g, lmfDynThreshSlider, "THRESH", fmtDb(lmfDynThreshSlider.getValue(), false));
    drawKnobReadout(g, lmfDynRangeSlider,  "RANGE",  fmtDb(lmfDynRangeSlider.getValue()));

    drawKnobReadout(g, hmfGainSlider,      "GAIN",   fmtDb(hmfGainSlider.getValue()));
    drawKnobReadout(g, hmfFreqSlider,      "FREQ",   fmtFreq(hmfFreqSlider.getValue()));
    drawKnobReadout(g, hmfQSlider,         "Q",      fmtQ(hmfQSlider.getValue()));
    drawKnobReadout(g, hmfDynThreshSlider, "THRESH", fmtDb(hmfDynThreshSlider.getValue(), false));
    drawKnobReadout(g, hmfDynRangeSlider,  "RANGE",  fmtDb(hmfDynRangeSlider.getValue()));

    drawKnobReadout(g, hfGainSlider,      "GAIN",   fmtDb(hfGainSlider.getValue()));
    drawKnobReadout(g, hfFreqSlider,      "FREQ",   fmtFreq(hfFreqSlider.getValue()));
    drawKnobReadout(g, hfDynThreshSlider, "THRESH", fmtDb(hfDynThreshSlider.getValue(), false));
    drawKnobReadout(g, hfDynRangeSlider,  "RANGE",  fmtDb(hfDynRangeSlider.getValue()));
}

juce::String NStripAudioProcessorEditor::fmtFreq(double hz)
{
    if (hz >= 1000.0)
        return juce::String(hz * 0.001, hz >= 10000.0 ? 1 : 2) + " kHz";
    return juce::String(static_cast<int>(std::round(hz))) + " Hz";
}

juce::String NStripAudioProcessorEditor::fmtDb(double db, bool showPlus)
{
    const juce::String prefix = (showPlus && db > 0.05) ? "+" : "";
    return prefix + juce::String(db, 1) + " dB";
}

juce::String NStripAudioProcessorEditor::fmtMs(double ms)
{
    if (ms >= 1000.0)
        return juce::String(ms * 0.001, 2) + " s";
    if (ms < 10.0)
        return juce::String(ms, 2) + " ms";
    return juce::String(static_cast<int>(std::round(ms))) + " ms";
}

juce::String NStripAudioProcessorEditor::fmtQ(double q)
{
    return "Q " + juce::String(q, 2);
}

juce::String NStripAudioProcessorEditor::fmtRatio(double r)
{
    return juce::String(r, 1) + ":1";
}

juce::String NStripAudioProcessorEditor::fmtPct(double pct)
{
    return juce::String(static_cast<int>(std::round(pct))) + "%";
}

#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1080;
constexpr int kBaseHeight = 590;
constexpr std::array<float, 4> kUiScales { 0.75f, 1.0f, 1.25f, 1.5f };

juce::String fmtSignedPct(double pct)
{
    const int v = static_cast<int>(std::round(pct));
    return (v > 0 ? "+" : "") + juce::String(v) + "%";
}

juce::String fmtScHpf(double hz)
{
    return (hz <= 20.5) ? "OFF" : nbundle::fmtFreq(hz);
}

juce::String fmtScLpf(double hz)
{
    return (hz >= 19950.0) ? "OFF" : nbundle::fmtFreq(hz);
}
} // namespace

//==============================================================================
// TraShaperOledDisplay
//==============================================================================
TraShaperOledDisplay::TraShaperOledDisplay(NTraShaperAudioProcessor& proc)
    : processor(proc)
{
}

void TraShaperOledDisplay::updateData(const NTraShaper::MeterSnapshot& meters)
{
    snap = meters;
    processor.getDsp().copyScopeHistory(scope.data(), NTraShaper::Processor::kScopeSize);
    repaint();
}

void TraShaperOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;

    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill(juce::ColourGradient(kSurfaceWell.darker(0.18f), bounds.getX(), bounds.getY(),
                                           kSurfaceWell.brighter(0.05f), bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle(bounds, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);

    const auto plot = bounds.reduced(10.0f, 8.0f).withTrimmedTop(24.0f).withTrimmedBottom(6.0f).withTrimmedRight(38.0f);
    const float midY = plot.getCentreY();
    const float halfH = plot.getHeight() * 0.48f;

    // Grid lines
    g.setColour(kCardBorder.withAlpha(0.45f));
    for (int i = 1; i <= 7; ++i)
    {
        const float gx = plot.getX() + (plot.getWidth() * static_cast<float>(i) / 8.0f);
        g.drawVerticalLine(static_cast<int>(gx), plot.getY(), plot.getBottom());
    }

    const std::array<float, 5> hFrac { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    for (float f : hFrac)
    {
        const float gy = plot.getY() + plot.getHeight() * f;
        g.setColour(std::abs(f - 0.5f) < 0.01f ? kBorderLight.withAlpha(0.65f) : kCardBorder.withAlpha(0.42f));
        g.drawHorizontalLine(static_cast<int>(gy), plot.getX(), plot.getRight());
    }

    // Right-hand gain/level scale labels
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kTextDim);
    g.drawText("+12 dB", static_cast<int>(plot.getRight() + 4), static_cast<int>(plot.getY() - 5), 34, 12, juce::Justification::centredLeft);
    g.drawText("0 dB",   static_cast<int>(plot.getRight() + 4), static_cast<int>(midY - 6),        34, 12, juce::Justification::centredLeft);
    g.drawText("-12 dB", static_cast<int>(plot.getRight() + 4), static_cast<int>(plot.getBottom() - 8), 34, 12, juce::Justification::centredLeft);

    // Build waveform and gain-curve paths
    constexpr int N = NTraShaper::Processor::kScopeSize;
    auto xFor = [&](int idx) -> float
    {
        return plot.getX() + (static_cast<float>(idx) / static_cast<float>(N - 1)) * plot.getWidth();
    };
    auto waveAmp = [&](float lin) -> float
    {
        // Soft-compressed visual scaling so both quiet tails and hot transients read clearly
        const float clamped = std::clamp(lin, 0.0f, 1.15f);
        return std::pow(clamped, 0.72f) * halfH * 0.94f;
    };
    auto gainY = [&](float db) -> float
    {
        const float norm = std::clamp(db / 14.0f, -1.0f, 1.0f);
        return midY - norm * halfH * 0.88f;
    };

    juce::Path inFill, outFill, outTopStroke, outBotStroke;
    juce::Path attLine, attFill, susLine, susFill;

    for (int i = 0; i < N; ++i)
    {
        const float x = xFor(i);
        const float inA = waveAmp(scope[static_cast<size_t>(i)].inPeak);
        const float outA = waveAmp(scope[static_cast<size_t>(i)].outPeak);

        if (i == 0)
        {
            inFill.startNewSubPath(x, midY - inA);
            outFill.startNewSubPath(x, midY - outA);
            outTopStroke.startNewSubPath(x, midY - outA);
            outBotStroke.startNewSubPath(x, midY + outA);

            const float ay = gainY(scope[0].attDb);
            const float sy = gainY(scope[0].susDb);
            attLine.startNewSubPath(x, ay);
            attFill.startNewSubPath(x, midY);
            attFill.lineTo(x, ay);
            susLine.startNewSubPath(x, sy);
            susFill.startNewSubPath(x, midY);
            susFill.lineTo(x, sy);
        }
        else
        {
            inFill.lineTo(x, midY - inA);
            outFill.lineTo(x, midY - outA);
            outTopStroke.lineTo(x, midY - outA);
            outBotStroke.lineTo(x, midY + outA);

            const float ay = gainY(scope[static_cast<size_t>(i)].attDb);
            const float sy = gainY(scope[static_cast<size_t>(i)].susDb);
            attLine.lineTo(x, ay);
            attFill.lineTo(x, ay);
            susLine.lineTo(x, sy);
            susFill.lineTo(x, sy);
        }
    }

    for (int i = N - 1; i >= 0; --i)
    {
        const float x = xFor(i);
        inFill.lineTo(x, midY + waveAmp(scope[static_cast<size_t>(i)].inPeak));
        outFill.lineTo(x, midY + waveAmp(scope[static_cast<size_t>(i)].outPeak));
    }
    inFill.closeSubPath();
    outFill.closeSubPath();

    attFill.lineTo(xFor(N - 1), midY);
    attFill.closeSubPath();
    susFill.lineTo(xFor(N - 1), midY);
    susFill.closeSubPath();

    // 1. Input waveform silhouette (cool muted slate)
    g.setColour(kTextMuted.withAlpha(0.24f));
    g.fillPath(inFill);
    g.setColour(kTextMuted.withAlpha(0.42f));
    g.strokePath(inFill, juce::PathStrokeType(0.9f));

    // 2. Shaped output waveform (Champagne Gold glow)
    g.setGradientFill(juce::ColourGradient(kGold.withAlpha(0.32f), plot.getX(), plot.getY(),
                                           kGold.withAlpha(0.14f), plot.getX(), midY, false));
    g.fillPath(outFill);
    g.setColour(kGold.withAlpha(0.88f));
    g.strokePath(outTopStroke, juce::PathStrokeType(1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(kGold.withAlpha(0.55f));
    g.strokePath(outBotStroke, juce::PathStrokeType(1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // 3. Real-time Sustain gain curve overlay (Sapphire)
    g.setColour(kSky.withAlpha(0.16f));
    g.fillPath(susFill);
    g.setColour(kSky.withAlpha(0.92f));
    g.strokePath(susLine, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // 4. Real-time Attack gain curve overlay (Warm Coral / Bright Gold)
    g.setColour(kCoral.withAlpha(0.18f));
    g.fillPath(attFill);
    g.setColour(kCoral.brighter(0.18f));
    g.strokePath(attLine, juce::PathStrokeType(1.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // --- Top HUD inside OLED ---
    const int hudY = static_cast<int>(bounds.getY()) + 7;
    int hudX = static_cast<int>(bounds.getX()) + 10;

    // Mode pill
    const juce::String chTag = (snap.channelMode == 1) ? " M-S" : (snap.channelMode == 2 ? " DUAL" : "");
    const juce::String modeTxt = (snap.isMultiband ? "3-BAND LR4" : "SINGLE") + chTag;
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    const int modeW = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), modeTxt) + 14;
    const juce::Rectangle<float> modePill(static_cast<float>(hudX), static_cast<float>(hudY), static_cast<float>(modeW), 16.0f);
    g.setColour(kGold.withAlpha(0.16f));
    g.fillRoundedRectangle(modePill, 3.5f);
    g.setColour(kGold.withAlpha(0.55f));
    g.drawRoundedRectangle(modePill, 3.5f, 0.8f);
    g.setColour(kGoldBright);
    g.drawText(modeTxt, modePill, juce::Justification::centred);
    hudX += modeW + 8;

    if (snap.extScActive)
    {
        const juce::String scTxt = "EXT SC";
        const int scW = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), scTxt) + 12;
        const juce::Rectangle<float> scPill(static_cast<float>(hudX), static_cast<float>(hudY), static_cast<float>(scW), 16.0f);
        g.setColour(kSky.withAlpha(0.18f));
        g.fillRoundedRectangle(scPill, 3.5f);
        g.setColour(kSky.withAlpha(0.65f));
        g.drawRoundedRectangle(scPill, 3.5f, 0.8f);
        g.setColour(kSky);
        g.drawText(scTxt, scPill, juce::Justification::centred);
        hudX += scW + 8;
    }

    // Crossover readout
    if (snap.isMultiband)
    {
        const juce::String xoverTxt = "XOVER  " + nbundle::fmtFreq(snap.lowXoverHz) + "  /  " + nbundle::fmtFreq(snap.highXoverHz);
        g.setColour(kTextMuted);
        g.drawText(xoverTxt, hudX, hudY, 175, 16, juce::Justification::centredLeft);
        hudX += 180;

        // Per-band live gain modulation pills
        const std::array<const char*, 3> bNames { "LO", "MID", "HI" };
        const std::array<juce::Colour, 3> bCols { kCoral, kSky, kEmerald };
        for (int b = 0; b < 3; ++b)
        {
            const float v = snap.bandGainDb[static_cast<size_t>(b)];
            const juce::String txt = juce::String(bNames[static_cast<size_t>(b)]) + " " + nbundle::fmtDb(v, true);
            g.setColour(bCols[static_cast<size_t>(b)].withAlpha(0.90f));
            g.drawText(txt, hudX, hudY, 74, 16, juce::Justification::centredLeft);
            hudX += 76;
        }
    }
    else
    {
        const juce::String txt = "FULLBAND MOD  " + nbundle::fmtDb(snap.gainModDb, true);
        g.setColour(kGoldBright);
        g.drawText(txt, hudX, hudY, 170, 16, juce::Justification::centredLeft);
        hudX += 176;
    }

    if (snap.lookaheadActive && snap.latencySamples > 0)
    {
        const juce::String lookTxt = "LOOK " + juce::String(snap.latencySamples) + " smp";
        const int lookW = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), lookTxt) + 12;
        const juce::Rectangle<float> lookPill(static_cast<float>(hudX), static_cast<float>(hudY), static_cast<float>(lookW), 16.0f);
        g.setColour(kCyan.withAlpha(0.16f));
        g.fillRoundedRectangle(lookPill, 3.5f);
        g.setColour(kCyan.withAlpha(0.55f));
        g.drawRoundedRectangle(lookPill, 3.5f, 0.8f);
        g.setColour(kCyan);
        g.drawText(lookTxt, lookPill, juce::Justification::centred);
    }

    // Top-right legend
    int legX = static_cast<int>(bounds.getRight()) - 10;
    if (snap.clipActive)
    {
        const juce::Rectangle<float> clipRect(static_cast<float>(legX - 42), static_cast<float>(hudY), 42.0f, 16.0f);
        g.setColour(kRedAlert.withAlpha(0.24f));
        g.fillRoundedRectangle(clipRect, 3.5f);
        g.setColour(kRedAlert);
        g.drawRoundedRectangle(clipRect, 3.5f, 0.9f);
        g.drawText("CLIP", clipRect, juce::Justification::centred);
        legX -= 50;
    }

    auto drawLegendItem = [&](const juce::String& label, juce::Colour col)
    {
        const int w = 38;
        legX -= w;
        g.setColour(col);
        g.fillEllipse(static_cast<float>(legX), static_cast<float>(hudY + 5), 6.0f, 6.0f);
        g.setColour(kTextMuted);
        g.drawText(label, legX + 9, hudY, w - 9, 16, juce::Justification::centredLeft);
        legX -= 4;
    };
    drawLegendItem("SUS", kSky);
    drawLegendItem("ATT", kCoral.brighter(0.18f));
    drawLegendItem("OUT", kGold);
    drawLegendItem("IN",  kTextMuted);
}

//==============================================================================
// NTraShaperAudioProcessorEditor
//==============================================================================
NTraShaperAudioProcessorEditor::NTraShaperAudioProcessorEditor(NTraShaperAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& state = processor.getState();

    // --- Header bar ---
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "eab354");
    powerBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(powerBtn);
    powerAtt = std::make_unique<ButtonAttachment>(state, NTraShaper::params::power, powerBtn);

    prevPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    nextPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(+1); };
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(prevPresetBtn);
    addAndMakeVisible(presetDisplay);
    addAndMakeVisible(nextPresetBtn);
    addAndMakeVisible(savePresetBtn);

    slotABtn.setClickingTogglesState(false);
    slotBBtn.setClickingTogglesState(false);
    slotABtn.getProperties().set("solidOn", true);
    slotBBtn.getProperties().set("solidOn", true);
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); updatePresetDisplay(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true);  refreshControlStates(); updatePresetDisplay(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); repaint(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); repaint(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    extScBtn.getProperties().set("accent", "4ea8e8");
    extScBtn.setTooltip("External Sidechain detection input");
    lookaheadBtn.getProperties().set("accent", "42b8d4");
    lookaheadBtn.setTooltip("1.5 ms Lookahead (sample-accurate transient tracking)");
    deltaBtn.getProperties().set("accent", "c78cff");
    clipBtn.getProperties().set("accent", "e87b4a");
    autoBtn.getProperties().set("accent", "42c288");
    addAndMakeVisible(extScBtn);
    addAndMakeVisible(lookaheadBtn);
    addAndMakeVisible(deltaBtn);
    addAndMakeVisible(clipBtn);
    addAndMakeVisible(autoBtn);
    extScAtt     = std::make_unique<ButtonAttachment>(state, NTraShaper::params::extSc,     extScBtn);
    lookaheadAtt = std::make_unique<ButtonAttachment>(state, NTraShaper::params::lookahead, lookaheadBtn);
    deltaAtt     = std::make_unique<ButtonAttachment>(state, NTraShaper::params::delta,     deltaBtn);
    clipAtt      = std::make_unique<ButtonAttachment>(state, NTraShaper::params::softClip,  clipBtn);
    autoAtt      = std::make_unique<ButtonAttachment>(state, NTraShaper::params::autoGain,  autoBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % static_cast<int>(kUiScales.size()), true); };
    addAndMakeVisible(scaleBtn);

    // --- Upper OLED & MeterBridge ---
    oledDisplay = std::make_unique<TraShaperOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // --- Crossover, Channel Mode & Detection Card ---
    for (int m = 0; m < NTraShaper::params::kModeCount; ++m)
    {
        auto& btn = modeBtns[static_cast<size_t>(m)];
        btn.setButtonText(NTraShaper::params::kModeNames[static_cast<size_t>(m)]);
        btn.getProperties().set("accent", "eab354");
        btn.getProperties().set("solidOn", true);
        btn.onClick = [this, m]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NTraShaper::params::mode, static_cast<float>(m));
            refreshControlStates();
            repaint();
        };
        addAndMakeVisible(btn);
    }

    for (int c = 0; c < NTraShaper::params::kChannelModeCount; ++c)
    {
        auto& btn = chModeBtns[static_cast<size_t>(c)];
        btn.setButtonText(NTraShaper::params::kChannelModeNames[static_cast<size_t>(c)]);
        btn.getProperties().set("accent", "4ea8e8");
        btn.getProperties().set("solidOn", true);
        btn.onClick = [this, c]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NTraShaper::params::channelMode, static_cast<float>(c));
            refreshControlStates();
            repaint();
        };
        addAndMakeVisible(btn);
    }

    auto wireKnobRepaint = [this](juce::Slider& s)
    {
        s.onValueChange = [this, &s]
        {
            const auto r = s.getBounds();
            repaint(r.getX() - 22, r.getY() - 16, r.getWidth() + 44, r.getHeight() + 34);
        };
    };

    nbundle::configureRotary(lowXoverSlider,     "eab354", false, 180.0);
    nbundle::configureRotary(highXoverSlider,    "eab354", false, 3200.0);
    nbundle::configureRotary(speedSlider,        "e87b4a", false, 55.0);
    nbundle::configureRotary(sustainSpeedSlider, "4ea8e8", false, 55.0);
    nbundle::configureRotary(scHpfSlider,        "42b8d4", false, 20.0);
    nbundle::configureRotary(scLpfSlider,        "42b8d4", false, 20000.0);
    wireKnobRepaint(lowXoverSlider);
    wireKnobRepaint(highXoverSlider);
    wireKnobRepaint(speedSlider);
    wireKnobRepaint(sustainSpeedSlider);
    wireKnobRepaint(scHpfSlider);
    wireKnobRepaint(scLpfSlider);
    addAndMakeVisible(lowXoverSlider);
    addAndMakeVisible(highXoverSlider);
    addAndMakeVisible(speedSlider);
    addAndMakeVisible(sustainSpeedSlider);
    addAndMakeVisible(scHpfSlider);
    addAndMakeVisible(scLpfSlider);
    lowXoverAtt     = std::make_unique<SliderAttachment>(state, NTraShaper::params::lowXover,     lowXoverSlider);
    highXoverAtt    = std::make_unique<SliderAttachment>(state, NTraShaper::params::highXover,    highXoverSlider);
    speedAtt        = std::make_unique<SliderAttachment>(state, NTraShaper::params::speed,        speedSlider);
    sustainSpeedAtt = std::make_unique<SliderAttachment>(state, NTraShaper::params::sustainSpeed, sustainSpeedSlider);
    scHpfAtt        = std::make_unique<SliderAttachment>(state, NTraShaper::params::scHpf,        scHpfSlider);
    scLpfAtt        = std::make_unique<SliderAttachment>(state, NTraShaper::params::scLpf,        scLpfSlider);

    // --- 3 Band Cards (Low / Mid / High) ---
    const std::array<const char*, NTraShaper::params::kNumBands> bandAccents { "e87b4a", "4ea8e8", "42c288" };
    for (int b = 0; b < NTraShaper::params::kNumBands; ++b)
    {
        const size_t ub = static_cast<size_t>(b);
        auto& bc = bands[ub];
        nbundle::configureRotary(bc.attackSlider,  bandAccents[ub], true, 0.0);
        nbundle::configureRotary(bc.sustainSlider, bandAccents[ub], true, 0.0);
        nbundle::configureRotary(bc.gainSlider,    "eab354",        true, 0.0);
        wireKnobRepaint(bc.attackSlider);
        wireKnobRepaint(bc.sustainSlider);
        wireKnobRepaint(bc.gainSlider);

        bc.soloBtn.getProperties().set("accent", "eab354");
        bc.soloBtn.getProperties().set("solidOn", true);
        bc.muteBtn.getProperties().set("accent", "e05252");
        bc.muteBtn.getProperties().set("solidOn", true);

        addAndMakeVisible(bc.attackSlider);
        addAndMakeVisible(bc.sustainSlider);
        addAndMakeVisible(bc.gainSlider);
        addAndMakeVisible(bc.soloBtn);
        addAndMakeVisible(bc.muteBtn);

        const std::array<const char*, NTraShaper::params::kShapeCount> shapeTips {
            "Tight timing (0.6x envelope length)",
            "Normal timing (1.0x envelope length)",
            "Loose timing (1.6x envelope length)"
        };
        for (int s = 0; s < NTraShaper::params::kShapeCount; ++s)
        {
            auto& sBtn = bc.shapeBtns[static_cast<size_t>(s)];
            sBtn.setButtonText(NTraShaper::params::kShapeShortNames[static_cast<size_t>(s)]);
            sBtn.setTooltip(shapeTips[static_cast<size_t>(s)]);
            sBtn.getProperties().set("accent", bandAccents[ub]);
            sBtn.getProperties().set("solidOn", true);
            sBtn.onClick = [this, ub, s]
            {
                nbundle::dsp::setParamPlain(processor.getState(), NTraShaper::params::kShapeIds[ub], static_cast<float>(s));
                refreshControlStates();
                repaint();
            };
            addAndMakeVisible(sBtn);
        }

        bc.attackAtt  = std::make_unique<SliderAttachment>(state, NTraShaper::params::kAttackIds[ub],  bc.attackSlider);
        bc.sustainAtt = std::make_unique<SliderAttachment>(state, NTraShaper::params::kSustainIds[ub], bc.sustainSlider);
        bc.gainAtt    = std::make_unique<SliderAttachment>(state, NTraShaper::params::kGainIds[ub],    bc.gainSlider);
        bc.soloAtt    = std::make_unique<ButtonAttachment>(state, NTraShaper::params::kSoloIds[ub],    bc.soloBtn);
        bc.muteAtt    = std::make_unique<ButtonAttachment>(state, NTraShaper::params::kMuteIds[ub],    bc.muteBtn);
    }

    // --- Tone Tilt & Output Card ---
    nbundle::configureRotary(attTiltSlider,     "e87b4a", true,  0.0);
    nbundle::configureRotary(susTiltSlider,     "4ea8e8", true,  0.0);
    nbundle::configureRotary(mixSlider,         "eab354", false, 100.0);
    nbundle::configureRotary(clipCeilingSlider, "e87b4a", false, -0.3);
    nbundle::configureRotary(outputSlider,      "f0a038", true,  0.0);
    wireKnobRepaint(attTiltSlider);
    wireKnobRepaint(susTiltSlider);
    wireKnobRepaint(mixSlider);
    wireKnobRepaint(clipCeilingSlider);
    wireKnobRepaint(outputSlider);
    attTiltSlider.setTooltip("Dynamic Attack Tone Tilt (1.2 kHz pivot): brighten or warm transients only");
    susTiltSlider.setTooltip("Dynamic Sustain Tone Tilt (1.2 kHz pivot): warm or brighten sustain/room tail only");
    addAndMakeVisible(attTiltSlider);
    addAndMakeVisible(susTiltSlider);
    addAndMakeVisible(mixSlider);
    addAndMakeVisible(clipCeilingSlider);
    addAndMakeVisible(outputSlider);
    attTiltAtt     = std::make_unique<SliderAttachment>(state, NTraShaper::params::attTilt,     attTiltSlider);
    susTiltAtt     = std::make_unique<SliderAttachment>(state, NTraShaper::params::susTilt,     susTiltSlider);
    mixAtt         = std::make_unique<SliderAttachment>(state, NTraShaper::params::mix,         mixSlider);
    clipCeilingAtt = std::make_unique<SliderAttachment>(state, NTraShaper::params::clipCeiling, clipCeilingSlider);
    outputAtt      = std::make_unique<SliderAttachment>(state, NTraShaper::params::output,      outputSlider);

    // --- PresetBrowser overlay (added LAST so it sits on top) ---
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nTraShaper";
    adapter.filePatterns = "*.xml";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> out;
        for (int i = 0; i < static_cast<int>(NTraShaper::presets::kFactoryPresets.size()); ++i)
        {
            const auto& fp = NTraShaper::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = fp.name;
            e.category = fp.category;
            e.isUser = false;
            e.factoryIndex = i;
            out.push_back(std::move(e));
        }

        const auto userDir = getUserPresetDir();
        if (userDir.isDirectory())
        {
            for (const auto& f : userDir.findChildFiles(juce::File::findFiles, false, "*.xml"))
            {
                nbundle::PresetEntry e;
                e.key = "user:" + f.getFullPathName();
                e.name = f.getFileNameWithoutExtension();
                e.category = nbundle::PresetBrowser::kUserCategory;
                e.isUser = true;
                e.file = f;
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
                return true;
            }
            statusOut = "Failed to load user preset.";
            return false;
        }
        currentUserPresetPath.clear();
        processor.setCurrentProgram(e.factoryIndex);
        statusOut = "Loaded " + e.name;
        return true;
    };
    adapter.onSaveAs = [this] { savePresetDialog(); };
    adapter.onInit = [this]
    {
        currentUserPresetPath.clear();
        processor.setCurrentProgram(static_cast<int>(NTraShaper::presets::kFactoryPresets.size()) - 1);
    };
    adapter.importPreset = [this](const juce::File& f, juce::String& statusOut) -> bool
    {
        if (processor.loadPresetFromFile(f))
        {
            currentUserPresetPath = f.getFullPathName();
            statusOut = "Imported " + f.getFileNameWithoutExtension();
            return true;
        }
        statusOut = "Invalid preset XML.";
        return false;
    };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this]
    {
        refreshControlStates();
        updatePresetDisplay();
        repaint();
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    presetBrowser->refresh();
    addChildComponent(*presetBrowser);

    presetDisplay.onClick = [this]
    {
        if (!presetBrowser) return;
        if (presetBrowser->isOpen())
            presetBrowser->close();
        else
        {
            presetBrowser->refresh();
            presetBrowser->open();
        }
    };

    const float savedScale = nbundle::loadSavedUiScale("nTraShaper", 1.0f);
    setSize(kBaseWidth, kBaseHeight);
    applyUiScale(nbundle::nearestScaleIndex(savedScale, kUiScales), false);
    refreshControlStates();
    updatePresetDisplay();
    startTimerHz(30);
}

NTraShaperAudioProcessorEditor::~NTraShaperAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NTraShaperAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nTraShaper")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NTraShaperAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, static_cast<int>(kUiScales.size()) - 1);
    const float sc = kUiScales[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(juce::String(static_cast<int>(std::round(sc * 100.0f))) + "%");
    setScaleFactor(sc);
    setSize(kBaseWidth, kBaseHeight);
    if (persist)
        nbundle::saveUiScale("nTraShaper", sc);
}

void NTraShaperAudioProcessorEditor::savePresetDialog()
{
    const auto dir = getUserPresetDir();
    fileChooser = std::make_unique<juce::FileChooser>("Save nTraShaper Preset", dir.getChildFile("My Preset.xml"), "*.xml");
    juce::Component::SafePointer<NTraShaperAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f == juce::File())
                                     return;
                                 if (!f.hasFileExtension(".xml"))
                                     f = f.withFileExtension(".xml");
                                 if (safeThis->processor.savePresetToFile(f))
                                 {
                                     safeThis->currentUserPresetPath = f.getFullPathName();
                                     if (safeThis->presetBrowser)
                                         safeThis->presetBrowser->refresh();
                                     safeThis->updatePresetDisplay();
                                 }
                             });
}

void NTraShaperAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    const juce::String tag = isUser ? "USER" : "FACTORY";
    const juce::String name = processor.getCurrentPresetName();
    juce::String detail;
    if (!isUser)
    {
        const int idx = processor.getCurrentProgram();
        if (idx >= 0 && idx < static_cast<int>(NTraShaper::presets::kFactoryPresets.size()))
            detail = NTraShaper::presets::kFactoryPresets[static_cast<size_t>(idx)].category;
    }
    presetDisplay.setContent(tag, name, detail, isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NTraShaperAudioProcessorEditor::refreshControlStates()
{
    auto& state = processor.getState();
    const int modeIdx = nbundle::dsp::loadInt(state, NTraShaper::params::mode, 1);
    const bool isMb = (modeIdx != 0);
    const int chModeIdx = nbundle::dsp::loadInt(state, NTraShaper::params::channelMode, 0);
    const bool clipOn = nbundle::dsp::loadBool(state, NTraShaper::params::softClip, true);

    for (int m = 0; m < NTraShaper::params::kModeCount; ++m)
        modeBtns[static_cast<size_t>(m)].setToggleState(m == modeIdx, juce::dontSendNotification);

    for (int c = 0; c < NTraShaper::params::kChannelModeCount; ++c)
        chModeBtns[static_cast<size_t>(c)].setToggleState(c == chModeIdx, juce::dontSendNotification);

    lowXoverSlider.setEnabled(isMb);
    highXoverSlider.setEnabled(isMb);
    clipCeilingSlider.setEnabled(clipOn);

    for (int b = 0; b < NTraShaper::params::kNumBands; ++b)
    {
        const size_t ub = static_cast<size_t>(b);
        auto& bc = bands[ub];
        const int shapeIdx = std::clamp(nbundle::dsp::loadInt(state, NTraShaper::params::kShapeIds[ub], 1),
                                        0, NTraShaper::params::kShapeCount - 1);
        const bool bandEnabled = (b == 0) || isMb;
        for (int s = 0; s < NTraShaper::params::kShapeCount; ++s)
        {
            bc.shapeBtns[static_cast<size_t>(s)].setToggleState(s == shapeIdx, juce::dontSendNotification);
            bc.shapeBtns[static_cast<size_t>(s)].setEnabled(bandEnabled);
        }

        if (b >= 1)
        {
            bc.attackSlider.setEnabled(isMb);
            bc.sustainSlider.setEnabled(isMb);
            bc.gainSlider.setEnabled(isMb);
            bc.soloBtn.setEnabled(isMb);
            bc.muteBtn.setEnabled(isMb);
        }
    }

    const bool slotB = processor.isSlotBActive();
    slotABtn.setToggleState(!slotB, juce::dontSendNotification);
    slotBBtn.setToggleState(slotB, juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());

    if (modeIdx != lastModeIdx || chModeIdx != lastChModeIdx || clipOn != lastClipOn)
    {
        lastModeIdx = modeIdx;
        lastChModeIdx = chModeIdx;
        lastClipOn = clipOn;
        repaint();
    }
}

void NTraShaperAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);

    meterBridge.setLevels(currentMeters.inDbL, currentMeters.inDbR,
                          currentMeters.outDbL, currentMeters.outDbR,
                          std::abs(currentMeters.gainModDb), true);

    refreshControlStates();

    // Repaint only the bottom status pill of outputCardRect when its values change (no 30 Hz full repaint)
    if (currentMeters.clipActive != lastPaintedMeters.clipActive
        || std::abs(currentMeters.autoGainDb - lastPaintedMeters.autoGainDb) > 0.05f)
    {
        repaint(outputCardRect.withTrimmedTop(outputCardRect.getHeight() - 34));
        lastPaintedMeters = currentMeters;
    }
}

void NTraShaperAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header bar background
    const juce::Rectangle<int> headerRect(0, 0, kBaseWidth, 46);
    g.setColour(kBgHeader);
    g.fillRect(headerRect);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(45, 0.0f, static_cast<float>(kBaseWidth));

    // Brand badge
    drawBrandBadge(g, { 12, 4, 136, 38 }, "nTraShaper", "TRANSIENT SHAPER");

    auto& state = processor.getState();
    const bool isMb = (nbundle::dsp::loadInt(state, NTraShaper::params::mode, 1) != 0);

    // --- Draw lower deck cards ---
    nbundle::drawCard(g, xoverCardRect, "MODE & DETECT", kGold);
    nbundle::drawCard(g, bandCardRects[0], isMb ? "LOW BAND" : "FULLBAND", kCoral);
    nbundle::drawCard(g, bandCardRects[1], "MID BAND",  isMb ? kSky : kCardBorder);
    nbundle::drawCard(g, bandCardRects[2], "HIGH BAND", isMb ? kEmerald : kCardBorder);
    nbundle::drawCard(g, outputCardRect, "TONE & OUTPUT", kAmber);

    // Crossover & Detection readouts
    nbundle::drawKnobReadout(g, lowXoverSlider,     "LOW XOVER",  nbundle::fmtFreq(lowXoverSlider.getValue()));
    nbundle::drawKnobReadout(g, highXoverSlider,    "HIGH XOVER", nbundle::fmtFreq(highXoverSlider.getValue()));
    nbundle::drawKnobReadout(g, speedSlider,        "ATT SPEED",  nbundle::fmtPct(speedSlider.getValue()));
    nbundle::drawKnobReadout(g, scHpfSlider,        "SC HPF",     fmtScHpf(scHpfSlider.getValue()));
    nbundle::drawKnobReadout(g, scLpfSlider,        "SC LPF",     fmtScLpf(scLpfSlider.getValue()));
    nbundle::drawKnobReadout(g, sustainSpeedSlider, "SUS SPEED",  nbundle::fmtPct(sustainSpeedSlider.getValue()));

    // Per-band readouts & timing label
    for (int b = 0; b < NTraShaper::params::kNumBands; ++b)
    {
        const auto& bc = bands[static_cast<size_t>(b)];
        const auto& r = bandCardRects[static_cast<size_t>(b)];
        nbundle::drawKnobReadout(g, bc.attackSlider,  "ATTACK",  fmtSignedPct(bc.attackSlider.getValue()));
        nbundle::drawKnobReadout(g, bc.sustainSlider, "SUSTAIN", fmtSignedPct(bc.sustainSlider.getValue()));
        nbundle::drawKnobReadout(g, bc.gainSlider,    "GAIN",    nbundle::fmtDb(bc.gainSlider.getValue(), true));

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour((b == 0 || isMb) ? kTextDim : kTextDim.withAlpha(0.45f));
        g.drawText("TIMING", r.getX() + 12, r.getBottom() - 42, r.getWidth() - 24, 12, juce::Justification::centred);
    }

    // Tone Tilt & Output readouts
    nbundle::drawKnobReadout(g, attTiltSlider,     "ATT TILT",  nbundle::fmtDb(attTiltSlider.getValue(), true));
    nbundle::drawKnobReadout(g, susTiltSlider,     "SUS TILT",  nbundle::fmtDb(susTiltSlider.getValue(), true));
    nbundle::drawKnobReadout(g, mixSlider,         "MIX",       nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, clipCeilingSlider, "CLIP CEIL", nbundle::fmtDb(clipCeilingSlider.getValue(), false));
    nbundle::drawKnobReadout(g, outputSlider,      "OUTPUT",    nbundle::fmtDb(outputSlider.getValue(), true));

    // Output status pill at bottom of OUTPUT card
    const auto pill = juce::Rectangle<float>(static_cast<float>(outputCardRect.getX() + 12),
                                             static_cast<float>(outputCardRect.getBottom() - 28),
                                             static_cast<float>(outputCardRect.getWidth() - 24),
                                             20.0f);
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(pill, 4.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(pill, 4.0f, 0.9f);

    const bool clipOn = nbundle::dsp::loadBool(state, NTraShaper::params::softClip, true);
    const bool autoOn = nbundle::dsp::loadBool(state, NTraShaper::params::autoGain, false);
    juce::String statusTxt;
    if (autoOn)
        statusTxt = "AUTO " + nbundle::fmtDb(currentMeters.autoGainDb, true);
    else if (clipOn)
        statusTxt = "2x OS CLIP " + nbundle::fmtDb(clipCeilingSlider.getValue(), false);
    else
        statusTxt = "CLEAN LINEAR OUT";

    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(currentMeters.clipActive ? kRedAlert : (autoOn ? kEmerald : kTextMuted));
    g.drawText(statusTxt, pill, juce::Justification::centred);
}

void NTraShaperAudioProcessorEditor::resized()
{
    // --- Top bar (h = 46) ---
    const int hy = 10;
    const int hh = 26;
    powerBtn.setBounds(156, hy, 26, hh);

    prevPresetBtn.setBounds(192, hy, 24, hh);
    presetDisplay.setBounds(218, hy, 248, hh);
    nextPresetBtn.setBounds(468, hy, 24, hh);
    savePresetBtn.setBounds(496, hy, 44, hh);

    slotABtn.setBounds(552, hy, 24, hh);
    copyABBtn.setBounds(578, hy, 20, hh);
    slotBBtn.setBounds(600, hy, 24, hh);

    undoBtn.setBounds(636, hy, 44, hh);
    redoBtn.setBounds(682, hy, 44, hh);

    scaleBtn.setBounds(kBaseWidth - 60, hy, 48, hh);
    autoBtn.setBounds(kBaseWidth - 114, hy, 48, hh);
    clipBtn.setBounds(kBaseWidth - 166, hy, 46, hh);
    deltaBtn.setBounds(kBaseWidth - 226, hy, 54, hh);
    lookaheadBtn.setBounds(kBaseWidth - 280, hy, 48, hh);
    extScBtn.setBounds(kBaseWidth - 340, hy, 54, hh);

    // --- Upper deck (y = 54 .. 274, h = 220) ---
    if (oledDisplay)
        oledDisplay->setBounds(12, 54, 974, 220);
    meterBridge.setBounds(994, 54, 74, 220);

    // --- Lower deck (y = 282 .. 578, h = 296) ---
    const int ly = 282;
    const int lh = 296;
    xoverCardRect    = { 12,  ly, 260, lh };
    bandCardRects[0] = { 280, ly, 178, lh };
    bandCardRects[1] = { 466, ly, 178, lh };
    bandCardRects[2] = { 652, ly, 178, lh };
    outputCardRect   = { 838, ly, 230, lh };

    // Crossover, Channel Mode & Detection controls
    {
        const auto& r = xoverCardRect;
        const int bw = (r.getWidth() - 24) / 2;
        modeBtns[0].setBounds(r.getX() + 10, r.getY() + 28, bw, 22);
        modeBtns[1].setBounds(r.getX() + 14 + bw, r.getY() + 28, bw, 22);

        const int cw = (r.getWidth() - 28) / 3;
        chModeBtns[0].setBounds(r.getX() + 10, r.getY() + 54, cw, 20);
        chModeBtns[1].setBounds(r.getX() + 14 + cw, r.getY() + 54, cw, 20);
        chModeBtns[2].setBounds(r.getX() + 18 + cw * 2, r.getY() + 54, r.getWidth() - 28 - cw * 2, 20);

        const int ks = 48;
        const int c0 = r.getX() + 46 - ks / 2;
        const int c1 = r.getX() + 130 - ks / 2;
        const int c2 = r.getX() + 214 - ks / 2;
        const int row1Y = r.getY() + 102;
        const int row2Y = r.getY() + 206;

        lowXoverSlider.setBounds(c0, row1Y, ks, ks);
        highXoverSlider.setBounds(c1, row1Y, ks, ks);
        speedSlider.setBounds(c2, row1Y, ks, ks);

        scHpfSlider.setBounds(c0, row2Y, ks, ks);
        scLpfSlider.setBounds(c1, row2Y, ks, ks);
        sustainSpeedSlider.setBounds(c2, row2Y, ks, ks);
    }

    // Band cards (Low / Mid / High)
    for (int b = 0; b < NTraShaper::params::kNumBands; ++b)
    {
        const auto& r = bandCardRects[static_cast<size_t>(b)];
        auto& bc = bands[static_cast<size_t>(b)];

        bc.muteBtn.setBounds(r.getRight() - 32, r.getY() + 7, 22, 18);
        bc.soloBtn.setBounds(r.getRight() - 57, r.getY() + 7, 22, 18);

        const int ks = 54;
        bc.attackSlider.setBounds(r.getX() + 18, r.getY() + 56, ks, ks);
        bc.sustainSlider.setBounds(r.getRight() - 18 - ks, r.getY() + 56, ks, ks);
        bc.gainSlider.setBounds(r.getCentreX() - ks / 2, r.getY() + 158, ks, ks);

        const int pad = 12;
        const int gap = 4;
        const int totalW = r.getWidth() - pad * 2;
        const int pillW = (totalW - gap * 2) / 3;
        const int pillY = r.getBottom() - 28;
        bc.shapeBtns[0].setBounds(r.getX() + pad, pillY, pillW, 20);
        bc.shapeBtns[1].setBounds(r.getX() + pad + pillW + gap, pillY, pillW, 20);
        bc.shapeBtns[2].setBounds(r.getX() + pad + (pillW + gap) * 2, pillY, totalW - (pillW + gap) * 2, 20);
    }

    // Tone Tilt & Output card
    {
        const auto& r = outputCardRect;
        const int tiltKs = 48;
        attTiltSlider.setBounds(r.getX() + 62 - tiltKs / 2, r.getY() + 56, tiltKs, tiltKs);
        susTiltSlider.setBounds(r.getX() + 168 - tiltKs / 2, r.getY() + 56, tiltKs, tiltKs);

        const int outKs = 46;
        const int row2Y = r.getY() + 172;
        mixSlider.setBounds(r.getX() + 39 - outKs / 2, row2Y, outKs, outKs);
        clipCeilingSlider.setBounds(r.getX() + 115 - outKs / 2, row2Y, outKs, outKs);
        outputSlider.setBounds(r.getX() + 191 - outKs / 2, row2Y, outKs, outKs);
    }

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseWidth, kBaseHeight);
}

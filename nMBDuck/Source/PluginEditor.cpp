#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
const std::array<juce::Colour, 3> kBandColours {
    nbundle::theme::kCoral,
    nbundle::theme::kGold,
    nbundle::theme::kSky
};
const std::array<const char*, 3> kBandHex {
    "e87b4a",
    "eab354",
    "4ea8e8"
};
} // namespace

//==============================================================================
// MultibandCurveOled
//==============================================================================
MultibandCurveOled::MultibandCurveOled(NMBDuckAudioProcessor& proc)
    : processor(proc)
{
    setTooltip("Left-drag points or midpoint tension handles; double-click to add/remove point; right-click for factory shapes");
}

void MultibandCurveOled::setSelectedBand(int bandIdx)
{
    selectedBand = std::clamp(bandIdx, 0, NMBDuck::kNumBands - 1);
    dragPointIdx = -1;
    dragTensionSeg = -1;
    repaint();
}

void MultibandCurveOled::updateMeters(const NMBDuck::MeterSnapshot& snap)
{
    meters = snap;
    repaint();
}

juce::Rectangle<float> MultibandCurveOled::getPlotArea() const noexcept
{
    return getLocalBounds().toFloat().reduced(14.0f, 14.0f);
}

juce::Point<float> MultibandCurveOled::curveToScreen(float x, float y, juce::Rectangle<float> plot) const noexcept
{
    return { plot.getX() + x * plot.getWidth(), plot.getBottom() - y * plot.getHeight() };
}

juce::Point<float> MultibandCurveOled::screenToCurve(juce::Point<float> pt, juce::Rectangle<float> plot) const noexcept
{
    return {
        std::clamp((pt.x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f),
        std::clamp((plot.getBottom() - pt.y) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f)
    };
}

int MultibandCurveOled::hitTestPoint(juce::Point<float> pos, juce::Rectangle<float> plot) const
{
    const auto curve = processor.getBandCurve(selectedBand);
    const auto& pts = curve.getPoints();
    for (int i = 0; i < static_cast<int>(pts.size()); ++i)
    {
        const auto sp = curveToScreen(pts[static_cast<size_t>(i)].x, pts[static_cast<size_t>(i)].y, plot);
        if (sp.getDistanceFrom(pos) <= 10.0f)
            return i;
    }
    return -1;
}

int MultibandCurveOled::hitTestTension(juce::Point<float> pos, juce::Rectangle<float> plot) const
{
    const auto curve = processor.getBandCurve(selectedBand);
    const auto& pts = curve.getPoints();
    for (int i = 0; i + 1 < static_cast<int>(pts.size()); ++i)
    {
        const auto& a = pts[static_cast<size_t>(i)];
        const auto& b = pts[static_cast<size_t>(i + 1)];
        if (b.x - a.x < 0.03f)
            continue;
        const float mx = 0.5f * (a.x + b.x);
        const float my = curve.evaluate(mx);
        if (curveToScreen(mx, my, plot).getDistanceFrom(pos) <= 9.0f)
            return i;
    }
    return -1;
}

void MultibandCurveOled::showContextMenu()
{
    juce::PopupMenu menu;
    const auto& shapes = NMBDuck::DuckCurve::getFactoryShapes();
    for (int i = 0; i < static_cast<int>(shapes.size()); ++i)
        menu.addItem(i + 1, shapes[static_cast<size_t>(i)].name);
    menu.addSeparator();
    menu.addItem(100, "Invert Vertically");
    menu.addItem(101, "Flip Horizontally");
    menu.addItem(102, "Copy Curve to All 3 Bands");

    juce::Component::SafePointer<MultibandCurveOled> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safeThis](int choice)
    {
        if (safeThis == nullptr || choice <= 0)
            return;
        auto& proc = safeThis->processor;
        const int b = safeThis->selectedBand;
        if (choice < 100)
        {
            proc.setBandCurve(b, NMBDuck::DuckCurve::fromShape(choice - 1));
        }
        else if (choice == 100)
        {
            auto c = proc.getBandCurve(b);
            c.invert();
            proc.setBandCurve(b, c);
        }
        else if (choice == 101)
        {
            auto c = proc.getBandCurve(b);
            c.flipHorizontally();
            proc.setBandCurve(b, c);
        }
        else if (choice == 102)
        {
            auto c = proc.getBandCurve(b);
            for (int dst = 0; dst < NMBDuck::kNumBands; ++dst)
                proc.setBandCurve(dst, c);
        }
        safeThis->repaint();
    });
}

void MultibandCurveOled::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto bounds = getLocalBounds().toFloat();
    drawOledFrame(g, bounds, kBandColours[static_cast<size_t>(selectedBand)], 7.0f);

    const auto plot = getPlotArea();

    // Subtle 8x4 rhythmic grid
    g.setColour(kCardBorder.withAlpha(0.55f));
    for (int i = 1; i < 8; ++i)
    {
        const float x = plot.getX() + plot.getWidth() * (static_cast<float>(i) / 8.0f);
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
    }
    for (int j = 1; j < 4; ++j)
    {
        const float y = plot.getY() + plot.getHeight() * (static_cast<float>(j) / 4.0f);
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
    }

    // Scrolling pre/post/sidechain waveform backdrop
    {
        juce::Path prePath, postPath;
        const int N = NMBDuck::kScopePoints;
        for (int k = 0; k < N; ++k)
        {
            const float x = plot.getX() + plot.getWidth() * (static_cast<float>(k) / static_cast<float>(N - 1));
            const float preH  = std::clamp(meters.wavePre[static_cast<size_t>(k)],  0.0f, 1.0f) * plot.getHeight() * 0.85f;
            const float postH = std::clamp(meters.wavePost[static_cast<size_t>(k)], 0.0f, 1.0f) * plot.getHeight() * 0.85f;
            if (k == 0)
            {
                prePath.startNewSubPath(x, plot.getBottom());
                postPath.startNewSubPath(x, plot.getBottom());
            }
            prePath.lineTo(x, plot.getBottom() - preH);
            postPath.lineTo(x, plot.getBottom() - postH);
        }
        prePath.lineTo(plot.getRight(), plot.getBottom());
        prePath.closeSubPath();
        postPath.lineTo(plot.getRight(), plot.getBottom());
        postPath.closeSubPath();

        g.setColour(kTextMuted.withAlpha(0.10f));
        g.fillPath(prePath);
        g.setColour(kBandColours[static_cast<size_t>(selectedBand)].withAlpha(0.16f));
        g.fillPath(postPath);
    }

    // Draw all 3 band curves (inactive bands first, active band glowing on top)
    auto drawBandCurve = [&](int b, bool isActive)
    {
        const auto curve = processor.getBandCurve(b);
        const float depth = std::clamp(nbundle::dsp::loadFloat(processor.getState(), NMBDuck::params::kBandDepth[static_cast<size_t>(b)], 100.0f) * 0.01f, 0.0f, 1.0f);
        const bool bypassed = nbundle::dsp::loadBool(processor.getState(), NMBDuck::params::kBandBypass[static_cast<size_t>(b)], false);
        const float effDepth = bypassed ? 0.0f : depth;
        const auto col = kBandColours[static_cast<size_t>(b)];

        juce::Path path;
        constexpr int kSteps = 160;
        for (int s = 0; s <= kSteps; ++s)
        {
            const float x = static_cast<float>(s) / static_cast<float>(kSteps);
            const float rawY = curve.evaluate(x);
            const float effY = 1.0f - effDepth * (1.0f - rawY);
            const auto pt = curveToScreen(x, effY, plot);
            if (s == 0) path.startNewSubPath(pt);
            else path.lineTo(pt);
        }

        if (isActive)
        {
            // Fill under active band duck area (from top unity down to curve)
            juce::Path duckArea = path;
            duckArea.lineTo(plot.getRight(), plot.getY());
            duckArea.lineTo(plot.getX(), plot.getY());
            duckArea.closeSubPath();
            g.setColour(col.withAlpha(0.11f));
            g.fillPath(duckArea);

            drawGlowingPath(g, path, col, 2.2f, 0.24f);

            // Raw un-scaled curve guide if depth < 98%
            if (effDepth < 0.98f)
            {
                juce::Path rawPath;
                for (int s = 0; s <= kSteps; ++s)
                {
                    const float x = static_cast<float>(s) / static_cast<float>(kSteps);
                    const auto pt = curveToScreen(x, curve.evaluate(x), plot);
                    if (s == 0) rawPath.startNewSubPath(pt);
                    else rawPath.lineTo(pt);
                }
                g.setColour(col.withAlpha(0.32f));
                g.strokePath(rawPath, juce::PathStrokeType(1.0f));
            }

            // Draw breakpoints & midpoint tension handles
            const auto& pts = curve.getPoints();
            for (int i = 0; i + 1 < static_cast<int>(pts.size()); ++i)
            {
                const auto& a = pts[static_cast<size_t>(i)];
                const auto& c = pts[static_cast<size_t>(i + 1)];
                if (c.x - a.x < 0.04f)
                    continue;
                const float mx = 0.5f * (a.x + c.x);
                const auto mp = curveToScreen(mx, curve.evaluate(mx), plot);
                g.setColour(kSurfaceWell);
                g.fillEllipse(mp.x - 3.5f, mp.y - 3.5f, 7.0f, 7.0f);
                g.setColour(col.withAlpha(0.85f));
                g.drawEllipse(mp.x - 3.5f, mp.y - 3.5f, 7.0f, 7.0f, 1.1f);
            }
            for (int i = 0; i < static_cast<int>(pts.size()); ++i)
            {
                const auto sp = curveToScreen(pts[static_cast<size_t>(i)].x, pts[static_cast<size_t>(i)].y, plot);
                g.setColour(kSurfaceWell);
                g.fillEllipse(sp.x - 5.0f, sp.y - 5.0f, 10.0f, 10.0f);
                g.setColour(i == dragPointIdx ? kTextMain : col);
                g.drawEllipse(sp.x - 5.0f, sp.y - 5.0f, 10.0f, 10.0f, 1.8f);
            }
        }
        else
        {
            g.setColour(col.withAlpha(bypassed ? 0.16f : 0.38f));
            g.strokePath(path, juce::PathStrokeType(1.3f));
        }
    };

    for (int b = 0; b < NMBDuck::kNumBands; ++b)
        if (b != selectedBand)
            drawBandCurve(b, false);
    drawBandCurve(selectedBand, true);

    // Active band playhead
    const float ph = std::clamp(meters.bandPhase[static_cast<size_t>(selectedBand)], 0.0f, 1.0f);
    const float phX = plot.getX() + ph * plot.getWidth();
    const auto activeCol = kBandColours[static_cast<size_t>(selectedBand)];
    g.setColour(activeCol.withAlpha(0.75f));
    g.drawVerticalLine(juce::roundToInt(phX), plot.getY(), plot.getBottom());

    // Top-left active band & GR badge
    const juce::String badge = juce::String(NMBDuck::params::kBandNames[static_cast<size_t>(selectedBand)])
        + " BAND  |  GR -" + juce::String(meters.bandGrDb[static_cast<size_t>(selectedBand)], 1) + " dB";
    g.setFont(makeMonoFont(10.5f, true));
    g.setColour(activeCol);
    g.drawText(badge, plot.toNearestInt().removeFromTop(16), juce::Justification::topLeft);

    // Top-right hint
    g.setFont(makeUiFont(9.5f));
    g.setColour(kTextMuted.withAlpha(0.75f));
    g.drawText("Right-click: Shapes / Invert / Flip", plot.toNearestInt().removeFromTop(16), juce::Justification::topRight);
}

void MultibandCurveOled::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showContextMenu();
        return;
    }
    const auto plot = getPlotArea();
    dragPointIdx = hitTestPoint(e.position, plot);
    dragTensionSeg = (dragPointIdx < 0) ? hitTestTension(e.position, plot) : -1;
    if (dragTensionSeg >= 0)
    {
        const auto curve = processor.getBandCurve(selectedBand);
        dragStartY = e.position.y;
        dragStartTension = curve.getPoints()[static_cast<size_t>(dragTensionSeg)].tension;
    }
}

void MultibandCurveOled::mouseDrag(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    if (dragPointIdx >= 0)
    {
        auto curve = processor.getBandCurve(selectedBand);
        const auto cp = screenToCurve(e.position, plot);
        curve.movePoint(dragPointIdx, cp.x, cp.y);
        processor.setBandCurve(selectedBand, curve);
        repaint();
    }
    else if (dragTensionSeg >= 0)
    {
        auto curve = processor.getBandCurve(selectedBand);
        const float dy = (e.position.y - dragStartY) / std::max(40.0f, plot.getHeight() * 0.5f);
        curve.setTension(dragTensionSeg, std::clamp(dragStartTension + dy, -1.0f, 1.0f));
        processor.setBandCurve(selectedBand, curve);
        repaint();
    }
}

void MultibandCurveOled::mouseUp(const juce::MouseEvent&)
{
    dragPointIdx = -1;
    dragTensionSeg = -1;
}

void MultibandCurveOled::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto plot = getPlotArea();
    const int hit = hitTestPoint(e.position, plot);
    auto curve = processor.getBandCurve(selectedBand);
    if (hit >= 0)
    {
        curve.removePoint(hit);
    }
    else
    {
        const auto cp = screenToCurve(e.position, plot);
        curve.addPoint(cp.x, cp.y);
    }
    processor.setBandCurve(selectedBand, curve);
    repaint();
}

//==============================================================================
// NMBDuckAudioProcessorEditor
//==============================================================================
NMBDuckAudioProcessorEditor::NMBDuckAudioProcessorEditor(NMBDuckAudioProcessor& p)
    : AudioProcessorEditor(&p),
      processor(p),
      curveOled(p)
{
    setLookAndFeel(&lookAndFeel);

    // Header
    powerBtn.setClickingTogglesState(true);
    powerBtn.getProperties().set("accent", "42c288");
    powerBtn.setTooltip("Master plugin power");
    addAndMakeVisible(powerBtn);
    powerAtt = std::make_unique<ButtonAtt>(processor.getState(), NMBDuck::params::kPower, powerBtn);

    prevPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        processor.setCurrentProgram((processor.getCurrentProgram() - 1 + n) % n);
        updatePresetDisplay();
        curveOled.repaint();
    };
    nextPresetBtn.onClick = [this]
    {
        const int n = processor.getNumPrograms();
        processor.setCurrentProgram((processor.getCurrentProgram() + 1) % n);
        updatePresetDisplay();
        curveOled.repaint();
    };
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(prevPresetBtn);
    addAndMakeVisible(presetDisplay);
    addAndMakeVisible(nextPresetBtn);
    addAndMakeVisible(savePresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };

    slotABtn.setClickingTogglesState(false);
    slotBBtn.setClickingTogglesState(false);
    slotABtn.onClick = [this] { processor.selectSlot(false); rebindSelectedBandControls(); curveOled.repaint(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true); rebindSelectedBandControls(); curveOled.repaint(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    undoBtn.onClick = [this] { processor.getUndoManager().undo(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);
    addAndMakeVisible(undoBtn);

    deltaBtn.setClickingTogglesState(true);
    deltaBtn.getProperties().set("accent", "eab354");
    deltaBtn.setTooltip("Audition exact removed ducking delta (Dry - Wet)");
    addAndMakeVisible(deltaBtn);
    deltaAtt = std::make_unique<ButtonAtt>(processor.getState(), NMBDuck::params::kDelta, deltaBtn);

    scListenBtn.setClickingTogglesState(true);
    scListenBtn.getProperties().set("accent", "42b8d4");
    scListenBtn.setTooltip("Audition filtered sidechain trigger input");
    addAndMakeVisible(scListenBtn);
    scListenAtt = std::make_unique<ButtonAtt>(processor.getState(), NMBDuck::params::kScListen, scListenBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % static_cast<int>(kScales.size())); };
    scaleBtn.setTooltip("Cycle UI scale (75% / 100% / 125% / 150%)");
    addAndMakeVisible(scaleBtn);

    // Main OLED & Meters
    addAndMakeVisible(curveOled);
    addAndMakeVisible(meterBridge);

    // 3 Band Selector Cards
    for (int b = 0; b < NMBDuck::kNumBands; ++b)
    {
        const auto bs = static_cast<size_t>(b);
        bandSelectBtns[bs].setButtonText(NMBDuck::params::kBandNames[bs]);
        bandSelectBtns[bs].getProperties().set("accent", kBandHex[bs]);
        bandSelectBtns[bs].onClick = [this, b] { selectBand(b); };
        addAndMakeVisible(bandSelectBtns[bs]);

        bandSoloBtns[bs].setButtonText("S");
        bandSoloBtns[bs].setClickingTogglesState(true);
        bandSoloBtns[bs].getProperties().set("accent", "eab354");
        bandSoloBtns[bs].setTooltip("Solo band");
        addAndMakeVisible(bandSoloBtns[bs]);
        bandSoloAtts[bs] = std::make_unique<ButtonAtt>(processor.getState(), NMBDuck::params::kBandSolo[bs], bandSoloBtns[bs]);

        bandBypassBtns[bs].setButtonText("B");
        bandBypassBtns[bs].setClickingTogglesState(true);
        bandBypassBtns[bs].getProperties().set("accent", "e05252");
        bandBypassBtns[bs].setTooltip("Bypass ducking on this band");
        addAndMakeVisible(bandBypassBtns[bs]);
        bandBypassAtts[bs] = std::make_unique<ButtonAtt>(processor.getState(), NMBDuck::params::kBandBypass[bs], bandBypassBtns[bs]);
    }

    // Selected Band Controls
    setupKnob(bandDepthSlider,  "DEPTH",  "eab354", "Ducking depth for selected band");
    setupKnob(bandOffsetSlider, "OFFSET", "eab354", "Cycle phase offset (-50..+50%)");
    setupKnob(bandSmoothSlider, "SMOOTH", "eab354", "Per-band anti-click slew smoothing");
    setupKnob(bandGainSlider,   "GAIN",   "eab354", "Per-band output makeup trim");
    setupKnob(xoverLowSlider,   "LO XOV", "e87b4a", "Low / Mid LR4 crossover frequency");
    setupKnob(xoverHighSlider,  "HI XOV", "4ea8e8", "Mid / High LR4 crossover frequency");

    xoverLowAtt  = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kXoverLowHz,  xoverLowSlider);
    xoverHighAtt = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kXoverHighHz, xoverHighSlider);

    bandRateLinkBtn.setClickingTogglesState(true);
    bandRateLinkBtn.getProperties().set("accent", "eab354");
    bandRateLinkBtn.setTooltip("Link band rate to Global Rate (disable for polyrhythms)");
    addAndMakeVisible(bandRateLinkBtn);

    const auto rates = NMBDuck::params::rateNames();
    for (int i = 0; i < rates.size(); ++i)
        bandRateCombo.addItem(rates[i], i + 1);
    addAndMakeVisible(bandRateCombo);

    for (int c = 0; c < NMBDuck::params::kChannelModeCount; ++c)
    {
        const auto cs = static_cast<size_t>(c);
        bandChBtns[cs].setButtonText(NMBDuck::params::kChannelModeNames[cs]);
        bandChBtns[cs].getProperties().set("accent", "eab354");
        bandChBtns[cs].onClick = [this, c]
        {
            nbundle::dsp::setParamPlain(processor.getState(),
                                        NMBDuck::params::kBandChMode[static_cast<size_t>(selectedBand)],
                                        static_cast<float>(c));
        };
        addAndMakeVisible(bandChBtns[cs]);
    }

    // Global Trigger, Sidechain & Master Controls
    for (int m = 0; m < NMBDuck::params::kTriggerModeCount; ++m)
    {
        const auto ms = static_cast<size_t>(m);
        triggerModeBtns[ms].setButtonText(NMBDuck::params::kTriggerModeNames[ms]);
        triggerModeBtns[ms].getProperties().set("accent", "eab354");
        triggerModeBtns[ms].onClick = [this, m]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NMBDuck::params::kTriggerMode, static_cast<float>(m));
        };
        addAndMakeVisible(triggerModeBtns[ms]);
    }

    for (int i = 0; i < rates.size(); ++i)
        globalRateCombo.addItem(rates[i], i + 1);
    addAndMakeVisible(globalRateCombo);
    globalRateAtt = std::make_unique<ComboAtt>(processor.getState(), NMBDuck::params::kGlobalRate, globalRateCombo);

    setupKnob(fadeSlider,         "FADE",   "eab354", "Anti-click raised-cosine cycle wrap fade");
    setupKnob(scThreshSlider,     "SC THR", "42b8d4", "Audio/Env sidechain threshold");
    setupKnob(scHoldSlider,       "HOLD",   "42b8d4", "Audio trigger retrigger hold time");
    setupKnob(lookaheadSlider,    "LOOK",   "42b8d4", "Sidechain lookahead (auto PDC)");
    setupKnob(envRelSlider,       "REL",    "42b8d4", "Env Follow band release time");
    setupKnob(bassMonoFreqSlider, "BM HZ",  "e87b4a", "Bass Mono crossover frequency");
    setupKnob(mixSlider,          "MIX",    "42c288", "Master wet/dry mix");
    setupKnob(outputSlider,       "OUT",    "eab354", "Master output gain");

    fadeAtt         = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kFadeMs,       fadeSlider);
    scThreshAtt     = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kScThreshold,  scThreshSlider);
    scHoldAtt       = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kScHoldMs,     scHoldSlider);
    lookaheadAtt    = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kScLookaheadMs, lookaheadSlider);
    envRelAtt       = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kEnvReleaseMs, envRelSlider);
    bassMonoFreqAtt = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kBassMonoFreq, bassMonoFreqSlider);
    mixAtt          = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kMix,          mixSlider);
    outputAtt       = std::make_unique<SliderAtt>(processor.getState(), NMBDuck::params::kOutputDb,     outputSlider);

    bassMonoBtn.setClickingTogglesState(true);
    bassMonoBtn.getProperties().set("accent", "e87b4a");
    bassMonoBtn.setTooltip("Collapse stereo side below BM HZ to mono");
    addAndMakeVisible(bassMonoBtn);
    bassMonoAtt = std::make_unique<ButtonAtt>(processor.getState(), NMBDuck::params::kBassMono, bassMonoBtn);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nMBDuck";
    adapter.filePatterns = "*.xml;*.nmbduck";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> list;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& pr = NMBDuck::presets::kFactoryPresets[static_cast<size_t>(i)];
            list.push_back({ "factory:" + juce::String(i), pr.name, pr.category, false, i, {} });
        }
        auto dir = getUserPresetDir();
        for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.xml"))
            list.push_back({ "user:" + f.getFullPathName(), f.getFileNameWithoutExtension(), "User", true, -1, f });
        return list;
    };
    adapter.getCurrentKey = [this]
    {
        return currentUserPresetPath.isNotEmpty()
            ? ("user:" + currentUserPresetPath)
            : ("factory:" + juce::String(processor.getCurrentProgram()));
    };
    adapter.loadPreset = [this](const nbundle::PresetEntry& e, juce::String& status)
    {
        if (!e.isUser)
        {
            currentUserPresetPath.clear();
            processor.setCurrentProgram(e.factoryIndex);
            status = "Loaded " + e.name;
            return true;
        }
        if (processor.loadPresetFromFile(e.file))
        {
            currentUserPresetPath = e.file.getFullPathName();
            status = "Loaded " + e.name;
            return true;
        }
        status = "Failed to load preset";
        return false;
    };
    adapter.onSaveAs = [this] { savePresetDialog(); };
    adapter.onInit = [this] { currentUserPresetPath.clear(); processor.initPreset(); };
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.onPresetChanged = [this] { updatePresetDisplay(); rebindSelectedBandControls(); curveOled.repaint(); };
    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    selectBand(0);
    updatePresetDisplay();

    const float savedScale = nbundle::loadSavedUiScale("nMBDuck", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    applyUiScale(scaleIndex);

    startTimerHz(30);
}

NMBDuckAudioProcessorEditor::~NMBDuckAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void NMBDuckAudioProcessorEditor::setupKnob(juce::Slider& s, const juce::String& name,
                                            const juce::String& accentHex, const juce::String& tip)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 15);
    s.setName(name);
    s.getProperties().set("accent", accentHex);
    s.setTooltip(tip);
    addAndMakeVisible(s);
}

void NMBDuckAudioProcessorEditor::selectBand(int bandIdx)
{
    selectedBand = std::clamp(bandIdx, 0, NMBDuck::kNumBands - 1);
    curveOled.setSelectedBand(selectedBand);
    rebindSelectedBandControls();
    repaint();
}

void NMBDuckAudioProcessorEditor::rebindSelectedBandControls()
{
    const auto bs = static_cast<size_t>(selectedBand);
    const juce::String hex = kBandHex[bs];

    bandDepthAtt.reset();
    bandOffsetAtt.reset();
    bandSmoothAtt.reset();
    bandGainAtt.reset();
    bandRateLinkAtt.reset();
    bandRateAtt.reset();

    bandDepthSlider.getProperties().set("accent", hex);
    bandOffsetSlider.getProperties().set("accent", hex);
    bandSmoothSlider.getProperties().set("accent", hex);
    bandGainSlider.getProperties().set("accent", hex);

    auto& st = processor.getState();
    bandDepthAtt    = std::make_unique<SliderAtt>(st, NMBDuck::params::kBandDepth[bs],    bandDepthSlider);
    bandOffsetAtt   = std::make_unique<SliderAtt>(st, NMBDuck::params::kBandOffset[bs],   bandOffsetSlider);
    bandSmoothAtt   = std::make_unique<SliderAtt>(st, NMBDuck::params::kBandSmooth[bs],   bandSmoothSlider);
    bandGainAtt     = std::make_unique<SliderAtt>(st, NMBDuck::params::kBandGainDb[bs],   bandGainSlider);
    bandRateLinkAtt = std::make_unique<ButtonAtt>(st, NMBDuck::params::kBandRateLink[bs], bandRateLinkBtn);
    bandRateAtt     = std::make_unique<ComboAtt> (st, NMBDuck::params::kBandRate[bs],     bandRateCombo);
}

void NMBDuckAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory());
}

void NMBDuckAudioProcessorEditor::applyUiScale(int newIdx)
{
    scaleIndex = std::clamp(newIdx, 0, static_cast<int>(kScales.size()) - 1);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(juce::String(static_cast<int>(std::round(sc * 100.0f))) + "%");
    nbundle::saveUiScale("nMBDuck", sc);
    setSize(juce::roundToInt(static_cast<float>(kBaseW) * sc),
            juce::roundToInt(static_cast<float>(kBaseH) * sc));
    setScaleFactor(sc);
}

juce::File NMBDuckAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("nBundleAudio/nMBDuck/Presets");
    dir.createDirectory();
    return dir;
}

void NMBDuckAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>("Save nMBDuck Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NMBDuckAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis](const juce::FileChooser& fc)
        {
            if (safeThis == nullptr)
                return;
            auto f = fc.getResult();
            if (f != juce::File {})
            {
                if (!f.hasFileExtension(".xml"))
                    f = f.withFileExtension(".xml");
                if (safeThis->processor.savePresetToFile(f))
                {
                    safeThis->currentUserPresetPath = f.getFullPathName();
                    safeThis->updatePresetDisplay();
                }
            }
        });
}

void NMBDuckAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    curveOled.updateMeters(currentMeters);

    const float maxGr = std::max({ currentMeters.bandGrDb[0], currentMeters.bandGrDb[1], currentMeters.bandGrDb[2] });
    meterBridge.setLevels(currentMeters.inPeakDbL, currentMeters.inPeakDbR,
                          currentMeters.outPeakDbL, currentMeters.outPeakDbR, maxGr, true);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);

    for (int b = 0; b < NMBDuck::kNumBands; ++b)
        bandSelectBtns[static_cast<size_t>(b)].setToggleState(b == selectedBand, juce::dontSendNotification);

    const int curCh = nbundle::dsp::loadInt(processor.getState(),
                                            NMBDuck::params::kBandChMode[static_cast<size_t>(selectedBand)], 0);
    for (int c = 0; c < NMBDuck::params::kChannelModeCount; ++c)
        bandChBtns[static_cast<size_t>(c)].setToggleState(c == curCh, juce::dontSendNotification);

    const int curTrig = nbundle::dsp::loadInt(processor.getState(), NMBDuck::params::kTriggerMode, 0);
    for (int m = 0; m < NMBDuck::params::kTriggerModeCount; ++m)
        triggerModeBtns[static_cast<size_t>(m)].setToggleState(m == curTrig, juce::dontSendNotification);

    const bool linked = nbundle::dsp::loadBool(processor.getState(),
                                               NMBDuck::params::kBandRateLink[static_cast<size_t>(selectedBand)], true);
    bandRateCombo.setEnabled(!linked);

    repaint();
}

void NMBDuckAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header Bar
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 46);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(45, 0.0f, static_cast<float>(kBaseW));
    drawBrandBadge(g, { 14, 5, 160, 36 }, "nMBDuck", "3-BAND MULTIBAND DUCKER");

    // 3 Band Selector Cards
    const float loHz = nbundle::dsp::loadFloat(processor.getState(), NMBDuck::params::kXoverLowHz, 180.0f);
    const float hiHz = nbundle::dsp::loadFloat(processor.getState(), NMBDuck::params::kXoverHighHz, 2500.0f);
    auto fmtHz = [](float hz) { return hz >= 1000.0f ? (juce::String(hz * 0.001f, 1) + "k") : juce::String(static_cast<int>(std::round(hz))); };
    const std::array<juce::String, 3> ranges {
        "20 - " + fmtHz(loHz) + " Hz",
        fmtHz(loHz) + " - " + fmtHz(hiHz) + " Hz",
        fmtHz(hiHz) + " - 20k Hz"
    };

    for (int b = 0; b < NMBDuck::kNumBands; ++b)
    {
        const auto bs = static_cast<size_t>(b);
        const auto r = bandStripRects[bs].toFloat();
        const auto col = kBandColours[bs];
        const bool isSel = (b == selectedBand);

        g.setGradientFill(juce::ColourGradient(kCardTop, r.getX(), r.getY(), kCardBg, r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(isSel ? col.withAlpha(0.85f) : kCardBorder);
        g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, isSel ? 1.5f : 1.0f);

        g.setFont(makeMonoFont(9.5f));
        g.setColour(kTextMuted);
        g.drawText(ranges[bs], r.toNearestInt().reduced(8, 0).withY(r.toNearestInt().getY() + 34).withHeight(14),
                   juce::Justification::centredLeft);

        // Live per-band GR bar
        const float gr = currentMeters.bandGrDb[bs];
        const float norm = std::clamp(gr / 24.0f, 0.0f, 1.0f);
        const auto barRect = juce::Rectangle<float>(r.getX() + 8.0f, r.getBottom() - 22.0f, r.getWidth() - 16.0f, 6.0f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(barRect, 3.0f);
        g.setColour(col);
        g.fillRoundedRectangle(barRect.withWidth(barRect.getWidth() * norm), 3.0f);

        g.setFont(makeMonoFont(9.0f, true));
        g.setColour(gr > 0.3f ? col : kTextDim);
        g.drawText("-" + juce::String(gr, 1) + " dB",
                   r.toNearestInt().reduced(8, 0).withY(r.toNearestInt().getBottom() - 14).withHeight(12),
                   juce::Justification::centredRight);
    }

    // Bottom Cards
    auto drawCard = [&](juce::Rectangle<int> rect, const juce::String& title, juce::Colour accent)
    {
        const auto rf = rect.toFloat();
        g.setGradientFill(juce::ColourGradient(kCardTop, rf.getX(), rf.getY(), kCardBg, rf.getX(), rf.getBottom(), false));
        g.fillRoundedRectangle(rf, 7.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(rf.reduced(0.5f), 7.0f, 1.0f);
        g.setFont(makeUiFont(10.5f, true));
        g.setColour(accent);
        g.drawText(title, rect.reduced(12, 8).removeFromTop(16), juce::Justification::centredLeft);
    };

    const juce::String bandTitle = juce::String(NMBDuck::params::kBandNames[static_cast<size_t>(selectedBand)]) + " BAND SHAPER & CROSSOVER";
    drawCard(bandCardRect, bandTitle, kBandColours[static_cast<size_t>(selectedBand)]);
    drawCard(globalCardRect, "TRIGGER, SIDECHAIN & MASTER", kGold);

    // Crisp uppercase labels above every rotary knob
    auto drawKnobLabel = [&](const juce::Slider& s)
    {
        auto b = s.getBounds();
        g.setFont(makeUiFont(9.0f, true));
        g.setColour(kTextMuted);
        g.drawText(s.getName(), b.getX() - 4, b.getY() - 13, b.getWidth() + 8, 12, juce::Justification::centred);
    };
    drawKnobLabel(bandDepthSlider);
    drawKnobLabel(bandOffsetSlider);
    drawKnobLabel(bandSmoothSlider);
    drawKnobLabel(bandGainSlider);
    drawKnobLabel(xoverLowSlider);
    drawKnobLabel(xoverHighSlider);
    drawKnobLabel(fadeSlider);
    drawKnobLabel(scThreshSlider);
    drawKnobLabel(scHoldSlider);
    drawKnobLabel(lookaheadSlider);
    drawKnobLabel(envRelSlider);
    drawKnobLabel(bassMonoFreqSlider);
    drawKnobLabel(mixSlider);
    drawKnobLabel(outputSlider);
}

void NMBDuckAudioProcessorEditor::resized()
{
    // Header (46 px)
    powerBtn.setBounds(178, 11, 44, 24);
    prevPresetBtn.setBounds(230, 11, 24, 24);
    presetDisplay.setBounds(258, 10, 224, 26);
    nextPresetBtn.setBounds(486, 11, 24, 24);
    savePresetBtn.setBounds(514, 11, 48, 24);

    slotABtn.setBounds(572, 11, 26, 24);
    copyABBtn.setBounds(600, 11, 22, 24);
    slotBBtn.setBounds(624, 11, 26, 24);
    undoBtn.setBounds(658, 11, 48, 24);

    deltaBtn.setBounds(716, 11, 56, 24);
    scListenBtn.setBounds(778, 11, 38, 24);
    scaleBtn.setBounds(874, 11, 52, 24);

    // Top Band Cards (left column, 152 px wide) + Curve OLED (center) + MeterBridge (right, 86 px)
    const int topY = 58;
    const int topH = 270;
    const int cardH = (topH - 16) / 3;
    for (int b = 0; b < 3; ++b)
    {
        const auto bs = static_cast<size_t>(b);
        const int y = topY + b * (cardH + 8);
        bandStripRects[bs] = { 14, y, 152, cardH };
        bandSelectBtns[bs].setBounds(22, y + 6, 72, 22);
        bandSoloBtns[bs].setBounds(100, y + 6, 26, 22);
        bandBypassBtns[bs].setBounds(130, y + 6, 26, 22);
    }

    curveOled.setBounds(176, topY, 656, topH);
    meterBridge.setBounds(842, topY, 84, topH);

    // Bottom Cards
    const int botY = 340;
    const int botH = 226;
    bandCardRect   = { 14,  botY, 444, botH };
    globalCardRect = { 468, botY, 458, botH };

    // Selected Band Card layout
    {
        const int x0 = bandCardRect.getX() + 14;
        const int y0 = bandCardRect.getY() + 44;

        bandDepthSlider.setBounds(x0, y0, 78, 82);
        bandOffsetSlider.setBounds(x0 + 84, y0 + 6, 62, 74);
        bandSmoothSlider.setBounds(x0 + 152, y0 + 6, 62, 74);
        bandGainSlider.setBounds(x0 + 220, y0 + 6, 62, 74);
        xoverLowSlider.setBounds(x0 + 292, y0 + 6, 58, 74);
        xoverHighSlider.setBounds(x0 + 356, y0 + 6, 58, 74);

        const int row2Y = y0 + 112;
        bandRateLinkBtn.setBounds(x0, row2Y, 54, 24);
        bandRateCombo.setBounds(x0 + 60, row2Y, 84, 24);

        for (int c = 0; c < 3; ++c)
            bandChBtns[static_cast<size_t>(c)].setBounds(x0 + 164 + c * 52, row2Y, 48, 24);
    }

    // Global Trigger, Sidechain & Master Card layout (2 clean rows of 4 knobs)
    {
        const int x0 = globalCardRect.getX() + 14;
        const int y0 = globalCardRect.getY() + 30;

        for (int m = 0; m < 4; ++m)
            triggerModeBtns[static_cast<size_t>(m)].setBounds(x0 + m * 58, y0, 54, 22);
        globalRateCombo.setBounds(x0 + 240, y0, 86, 22);
        bassMonoBtn.setBounds(x0 + 334, y0, 96, 22);

        const int colW = 108;
        const int kw = 64;
        const int kh = 62;
        const int r1Y = y0 + 40;
        const int r2Y = r1Y + 80;
        auto placeCell = [&](juce::Slider& s, int col, int y)
        {
            const int cx = x0 + col * colW + (colW - kw) / 2;
            s.setBounds(cx, y, kw, kh);
        };
        placeCell(fadeSlider,         0, r1Y);
        placeCell(scThreshSlider,     1, r1Y);
        placeCell(scHoldSlider,       2, r1Y);
        placeCell(lookaheadSlider,    3, r1Y);

        placeCell(envRelSlider,       0, r2Y);
        placeCell(bassMonoFreqSlider, 1, r2Y);
        placeCell(mixSlider,          2, r2Y);
        placeCell(outputSlider,       3, r2Y);
    }

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds().reduced(24, 24));
}

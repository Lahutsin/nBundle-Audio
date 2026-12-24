#include "PluginEditor.h"
#include "NBundleDsp.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 1080;
constexpr int kBaseHeight = 540;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };

float ampToNorm(float lin) noexcept
{
    // Map linear peak amplitude [0 .. 1.60] (+4.1 dBFS) perceptually to [0 .. 1]
    const float clamped = std::clamp(lin / 1.60f, 0.0f, 1.0f);
    return std::pow(clamped, 0.76f);
}
} // namespace

//==============================================================================
// ClipperOledDisplay
//==============================================================================
ClipperOledDisplay::ClipperOledDisplay(NClipAudioProcessor& proc)
    : processor(proc)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void ClipperOledDisplay::mouseDown(const juce::MouseEvent&)
{
    processor.getDspMutable().resetPeakHold();
    repaint();
}

void ClipperOledDisplay::updateData(const NClip::MeterSnapshot& meters)
{
    latestMeters = meters;
    processor.getDsp().copyHistory(history);
    repaint();
}

void ClipperOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    using namespace nbundle::dsp;

    const auto b = getLocalBounds().toFloat();

    // Recessed OLED container
    nbundle::theme::drawOledFrame(g, b, kGold, 8.0f);

    auto& state = processor.getState();
    const int modeIdx     = std::clamp(loadInt(state, NClip::params::clipMode, 0), 0, NClip::params::kModeCount - 1);
    const int osIdx       = std::clamp(loadInt(state, NClip::params::oversampling, 2), 0, NClip::params::kOsCount - 1);
    const int stereoIdx   = std::clamp(loadInt(state, NClip::params::stereoMode, 0), 0, NClip::params::kStereoModeCount - 1);
    const int mbCurveIdx  = std::clamp(loadInt(state, NClip::params::mbCurve, 0), 0, NClip::params::kMbCurveCount - 1);
    const float ceilDb    = loadFloat(state, NClip::params::ceiling, -0.3f);
    const bool deltaOn    = loadBool(state, NClip::params::delta, false);
    const bool autoOn     = loadBool(state, NClip::params::autoGain, false);
    const bool strictOn   = loadBool(state, NClip::params::strictCeiling, true);
    const bool bypassed   = loadBool(state, NClip::params::bypass, false);
    const bool lowSolo    = loadBool(state, NClip::params::lowSolo, false);
    const bool midSolo    = loadBool(state, NClip::params::midSolo, false);
    const bool highSolo   = loadBool(state, NClip::params::highSolo, false);
    const bool lowBypass  = loadBool(state, NClip::params::lowBypass, false);
    const bool midBypass  = loadBool(state, NClip::params::midBypass, false);
    const bool highBypass = loadBool(state, NClip::params::highBypass, false);
    const float ceilLin   = static_cast<float>(dbToLin(ceilDb));

    // Top HUD strip inside OLED
    const auto hudRect = getLocalBounds().reduced(12, 7).removeFromTop(22);

    // Left HUD: Mode badge + OS badge + Stereo/ISP badges + Multiband per-band clip pills
    int hx = hudRect.getX();
    const int hy = hudRect.getY();

    auto drawPill = [&](const juce::String& text, juce::Colour col, bool filled = false)
    {
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        const int pw = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), text) + 14;
        const juce::Rectangle<float> pr(static_cast<float>(hx), static_cast<float>(hy + 2),
                                        static_cast<float>(pw), 18.0f);
        g.setColour(filled ? col : col.withAlpha(0.14f));
        g.fillRoundedRectangle(pr, 3.5f);
        g.setColour(col.withAlpha(filled ? 1.0f : 0.55f));
        g.drawRoundedRectangle(pr, 3.5f, 0.9f);
        g.setColour(filled ? kBgObsidian : col.brighter(0.2f));
        g.drawText(text, pr, juce::Justification::centred);
        hx += pw + 6;
    };

    if (bypassed)
        drawPill("BYPASSED", kTextMuted, false);
    else if (modeIdx == 4)
        drawPill(juce::String::fromUTF8("MULTI \xc2\xb7 ") + NClip::params::kMbCurveNames[static_cast<size_t>(mbCurveIdx)], kSky, false);
    else
        drawPill(NClip::params::kModeNames[static_cast<size_t>(modeIdx)], kGold, false);

    drawPill(juce::String(NClip::params::kOsNames[static_cast<size_t>(osIdx)]) + " OS", kTextMuted, false);

    if (stereoIdx > 0)
        drawPill(NClip::params::kStereoModeNames[static_cast<size_t>(stereoIdx)], kGold, false);

    if (strictOn && !bypassed)
        drawPill("ISP", kEmerald, false);

    if (deltaOn)
        drawPill("DELTA: CLIPPED PEAKS", kCoral, true);

    if (modeIdx == 4 && !bypassed)
    {
        drawPill(lowBypass  ? "L BYP" : ("L -" + juce::String(latestMeters.lowClipDb, 1)),  lowBypass  ? kTextDim : kCoral,   lowSolo);
        drawPill(midBypass  ? "M BYP" : ("M -" + juce::String(latestMeters.midClipDb, 1)),  midBypass  ? kTextDim : kSky,     midSolo);
        drawPill(highBypass ? "H BYP" : ("H -" + juce::String(latestMeters.highClipDb, 1)), highBypass ? kTextDim : kEmerald, highSolo);
    }

    // Right HUD: Live Clip dB + Max Clip dB + Auto-Gain offset
    int rx = hudRect.getRight();
    auto drawRightStat = [&](const juce::String& label, const juce::String& val, juce::Colour valCol)
    {
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        const int vw = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), val) + 6;
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        const int lw = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), label) + 4;

        rx -= vw;
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.setColour(valCol);
        g.drawText(val, rx, hy, vw, 20, juce::Justification::centredRight);

        rx -= lw;
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextDim);
        g.drawText(label, rx, hy + 1, lw, 19, juce::Justification::centredRight);

        rx -= 12;
    };

    if (autoOn)
        drawRightStat("AUTO", nbundle::fmtDb(latestMeters.autoGainDb, true), kEmerald);

    const float outPk = std::max(latestMeters.outPeakDbL, latestMeters.outPeakDbR);
    drawRightStat("OUT", juce::String(std::max(-60.0f, outPk), 1) + " dB",
                  outPk > -0.2f ? kRedAlert : kTextMain);

    drawRightStat("MAX", "-" + juce::String(latestMeters.maxClipDb, 1) + " dB",
                  latestMeters.maxClipDb > 0.1f ? kAmber : kTextMuted);

    drawRightStat("CLIP", "-" + juce::String(latestMeters.clipDb, 1) + " dB",
                  latestMeters.clipDb > 0.1f ? kCoral : kGold);

    // Waveform plot region
    const juce::Rectangle<float> plot(b.getX() + 12.0f, b.getY() + 34.0f,
                                      b.getWidth() - 72.0f, b.getHeight() - 46.0f);
    const float midY  = plot.getCentreY();
    const float halfH = plot.getHeight() * 0.48f;

    // Subtle horizontal dB grid lines (symmetric around center)
    const std::array<float, 4> gridDbs { 0.0f, -3.0f, -6.0f, -12.0f };
    g.setFont(juce::Font(juce::FontOptions(8.5f)));
    for (float db : gridDbs)
    {
        const float yOff = ampToNorm(static_cast<float>(dbToLin(db))) * halfH;
        g.setColour(kCardBorder.withAlpha(db == 0.0f ? 0.65f : 0.35f));
        g.drawHorizontalLine(juce::roundToInt(midY - yOff), plot.getX(), plot.getRight());
        g.drawHorizontalLine(juce::roundToInt(midY + yOff), plot.getX(), plot.getRight());

        g.setColour(kTextDim);
        const juce::String lbl = (db == 0.0f) ? "0 dB" : (juce::String(static_cast<int>(db)) + " dB");
        g.drawText(lbl, static_cast<int>(plot.getRight()) + 6, juce::roundToInt(midY - yOff) - 6,
                   50, 12, juce::Justification::centredLeft);
    }

    // Center zero-axis line
    g.setColour(kCardBorder.withAlpha(0.55f));
    g.drawHorizontalLine(juce::roundToInt(midY), plot.getX(), plot.getRight());

    // Build scrolling waveform polygons (pre-clip, post-clip, and clipped-off highlight)
    constexpr int N = NClip::Processor::kHistorySize;
    const float colW = plot.getWidth() / static_cast<float>(N - 1);

    juce::Path postPath;
    juce::Path postTopEdge;
    juce::Path postBotEdge;

    // Draw clipped-off transient bars first behind / above ceiling so they glow unmistakably
    for (int i = 0; i < N; ++i)
    {
        const auto& fr = history[static_cast<size_t>(i)];
        const float x = plot.getX() + static_cast<float>(i) * colW;
        const float preH  = ampToNorm(fr.prePeak) * halfH;
        const float postH = ampToNorm(fr.postPeak) * halfH;

        if (preH > postH + 0.6f)
        {
            const float clippedSpan = preH - postH;
            const float barW = std::max(1.5f, colW + 0.4f);

            // Top clipped peak region (warm coral/amber glow)
            g.setColour(kCoral.withAlpha(0.72f));
            g.fillRect(x - barW * 0.5f, midY - preH, barW, clippedSpan);
            g.setColour(kAmber.withAlpha(0.95f));
            g.fillRect(x - barW * 0.5f, midY - preH, barW, std::min(2.0f, clippedSpan));

            // Bottom clipped peak region (symmetric)
            g.setColour(kCoral.withAlpha(0.72f));
            g.fillRect(x - barW * 0.5f, midY + postH, barW, clippedSpan);
            g.setColour(kAmber.withAlpha(0.95f));
            g.fillRect(x - barW * 0.5f, midY + preH - std::min(2.0f, clippedSpan), barW, std::min(2.0f, clippedSpan));
        }
    }

    // Build smooth post-clip waveform body
    for (int i = 0; i < N; ++i)
    {
        const float x = plot.getX() + static_cast<float>(i) * colW;
        const float h = ampToNorm(history[static_cast<size_t>(i)].postPeak) * halfH;
        const float yt = midY - h;
        const float yb = midY + h;
        if (i == 0)
        {
            postPath.startNewSubPath(x, yt);
            postTopEdge.startNewSubPath(x, yt);
            postBotEdge.startNewSubPath(x, yb);
        }
        else
        {
            postPath.lineTo(x, yt);
            postTopEdge.lineTo(x, yt);
            postBotEdge.lineTo(x, yb);
        }
    }
    for (int i = N - 1; i >= 0; --i)
    {
        const float x = plot.getX() + static_cast<float>(i) * colW;
        const float h = ampToNorm(history[static_cast<size_t>(i)].postPeak) * halfH;
        postPath.lineTo(x, midY + h);
    }
    postPath.closeSubPath();

    const juce::Colour waveAccent = bypassed ? kTextMuted : (deltaOn ? kCoral : kGold);
    g.setGradientFill(juce::ColourGradient(waveAccent.withAlpha(0.32f), plot.getX(), midY - halfH,
                                           waveAccent.withAlpha(0.10f), plot.getX(), midY, false));
    g.fillPath(postPath);

    nbundle::theme::drawGlowingPath(g, postTopEdge, waveAccent.withAlpha(0.92f), 1.4f, 0.22f);
    nbundle::theme::drawGlowingPath(g, postBotEdge, waveAccent.withAlpha(0.92f), 1.4f, 0.22f);

    // Symmetric Champagne Gold Ceiling Lines (+CEIL and -CEIL)
    const float ceilOff = ampToNorm(ceilLin) * halfH;
    const float ceilTopY = midY - ceilOff;
    const float ceilBotY = midY + ceilOff;

    const float dashes[2] = { 5.0f, 4.0f };
    g.setColour(kGold.withAlpha(0.92f));
    g.drawDashedLine(juce::Line<float>(plot.getX(), ceilTopY, plot.getRight(), ceilTopY), dashes, 2, 1.35f);
    g.drawDashedLine(juce::Line<float>(plot.getX(), ceilBotY, plot.getRight(), ceilBotY), dashes, 2, 1.35f);

    // Right-side ceiling badge pill
    const juce::Rectangle<float> ceilPill(plot.getRight() + 4.0f, ceilBotY - 8.5f, 54.0f, 17.0f);
    g.setColour(kGold.withAlpha(0.18f));
    g.fillRoundedRectangle(ceilPill, 3.0f);
    g.setColour(kGold.withAlpha(0.75f));
    g.drawRoundedRectangle(ceilPill, 3.0f, 0.9f);
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kGoldBright);
    g.drawText(juce::String(ceilDb, 1) + " dB", ceilPill, juce::Justification::centred);
}

//==============================================================================
// NClipAudioProcessorEditor
//==============================================================================
NClipAudioProcessorEditor::NClipAudioProcessorEditor(NClipAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);

    auto& state = processor.getState();

    // Power / Bypass button (ON when not bypassed)
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    powerBtn.getProperties().set("solidOn", true);
    powerBtn.setToggleState(!nbundle::dsp::loadBool(state, NClip::params::bypass, false), juce::dontSendNotification);
    powerBtn.onClick = [this]
    {
        nbundle::dsp::setParamPlain(processor.getState(), NClip::params::bypass, powerBtn.getToggleState() ? 0.0f : 1.0f);
    };
    addAndMakeVisible(powerBtn);

    // Preset navigation
    prevPresetBtn.onClick = [this]
    {
        const int count = processor.getNumPrograms();
        if (count > 0)
        {
            const int next = (processor.getCurrentProgram() - 1 + count) % count;
            processor.setCurrentProgram(next);
            currentUserPresetPath.clear();
            updatePresetDisplay();
            refreshControlStates();
        }
    };
    addAndMakeVisible(prevPresetBtn);

    nextPresetBtn.onClick = [this]
    {
        const int count = processor.getNumPrograms();
        if (count > 0)
        {
            const int next = (processor.getCurrentProgram() + 1) % count;
            processor.setCurrentProgram(next);
            currentUserPresetPath.clear();
            updatePresetDisplay();
            refreshControlStates();
        }
    };
    addAndMakeVisible(nextPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser != nullptr)
        {
            presetBrowser->refresh();
            presetBrowser->open();
        }
    };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    // A/B Compare
    slotABtn.setClickingTogglesState(false);
    slotBBtn.setClickingTogglesState(false);
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);

    // Undo / Redo
    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    // Delta & Auto-Gain toggles
    deltaBtn.getProperties().set("accent", "e87b4a");
    deltaBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(deltaBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, NClip::params::delta, deltaBtn));

    autoGainBtn.getProperties().set("accent", "42c288");
    autoGainBtn.getProperties().set("solidOn", true);
    addAndMakeVisible(autoGainBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, NClip::params::autoGain, autoGainBtn));

    // Stereo Mode cycle button (L/R -> M/S -> LINKED)
    stereoModeBtn.getProperties().set("accent", "eab354");
    stereoModeBtn.setTooltip("Stereo Processing Mode: L/R, M/S, or Stereo-Linked Peak");
    stereoModeBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NClip::params::stereoMode, 0);
        const int next = (cur + 1) % NClip::params::kStereoModeCount;
        nbundle::dsp::setParamPlain(processor.getState(), NClip::params::stereoMode, static_cast<float>(next));
        refreshControlStates();
    };
    addAndMakeVisible(stereoModeBtn);

    // Oversampling cycle button (1x -> 2x -> 4x -> 8x)
    osBtn.getProperties().set("accent", "eab354");
    osBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NClip::params::oversampling, 2);
        const int next = (cur + 1) % NClip::params::kOsCount;
        nbundle::dsp::setParamPlain(processor.getState(), NClip::params::oversampling, static_cast<float>(next));
        refreshControlStates();
    };
    addAndMakeVisible(osBtn);

    // Scale cycle button
    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % static_cast<int>(kScales.size())); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<ClipperOledDisplay>(processor);
    oledDisplay->setTooltip("Click to reset Max Clip peak hold");
    addAndMakeVisible(*oledDisplay);
    meterBridge.addMouseListener(this, false);
    addAndMakeVisible(meterBridge);

    // Clip Mode selector buttons
    for (int i = 0; i < NClip::params::kModeCount; ++i)
    {
        auto& btn = modeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NClip::params::kModeShortNames[static_cast<size_t>(i)]);
        btn.getProperties().set("accent", i == 4 ? "4ea8e8" : "eab354");
        btn.getProperties().set("solidOn", true);
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NClip::params::clipMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    // Strict Ceiling (Post-OS ISP Guard) toggle
    strictCeilingBtn.getProperties().set("accent", "42c288");
    strictCeilingBtn.getProperties().set("solidOn", true);
    strictCeilingBtn.setTooltip("Strict Ceiling: Post-oversampling ISP & FIR overshoot guard");
    addAndMakeVisible(strictCeilingBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, NClip::params::strictCeiling, strictCeilingBtn));

    // Multiband curve selector & per-band Solo / Bypass buttons
    mbCurveBtn.getProperties().set("accent", "4ea8e8");
    mbCurveBtn.setTooltip("Multiband Clipping Curve (HARD / SOFT / TUBE / CUBIC)");
    mbCurveBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NClip::params::mbCurve, 0);
        const int next = (cur + 1) % NClip::params::kMbCurveCount;
        nbundle::dsp::setParamPlain(processor.getState(), NClip::params::mbCurve, static_cast<float>(next));
        refreshControlStates();
    };
    addAndMakeVisible(mbCurveBtn);

    auto bindBandToggle = [&](juce::ToggleButton& btn, const char* paramId, const juce::String& accentHex, const juce::String& tip)
    {
        btn.getProperties().set("accent", accentHex);
        btn.getProperties().set("solidOn", true);
        btn.setTooltip(tip);
        addAndMakeVisible(btn);
        buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, paramId, btn));
    };
    bindBandToggle(lowSoloBtn,    NClip::params::lowSolo,    "eab354", "Solo Low Band");
    bindBandToggle(midSoloBtn,    NClip::params::midSolo,    "eab354", "Solo Mid Band");
    bindBandToggle(highSoloBtn,   NClip::params::highSolo,   "eab354", "Solo High Band");
    bindBandToggle(lowBypassBtn,  NClip::params::lowBypass,  "e87b4a", "Bypass Low Band Clipping");
    bindBandToggle(midBypassBtn,  NClip::params::midBypass,  "e87b4a", "Bypass Mid Band Clipping");
    bindBandToggle(highBypassBtn, NClip::params::highBypass, "e87b4a", "Bypass High Band Clipping");

    // Static Gain Link (1:1 Input <-> Output inverse compensation)
    gainLinkBtn.getProperties().set("accent", "eab354");
    gainLinkBtn.getProperties().set("solidOn", true);
    gainLinkBtn.setTooltip("Gain Link: 1:1 inverse output compensation for Input Drive");
    addAndMakeVisible(gainLinkBtn);
    buttonAttachments.push_back(std::make_unique<ButtonAttachment>(state, NClip::params::gainLink, gainLinkBtn));

    // Configure rotary knobs (repaint only knob readout area on change instead of 30 Hz full repaint)
    auto bindKnob = [&](juce::Slider& s, const char* paramId, const juce::String& accentHex, bool bipolar, double defVal)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        s.onValueChange = [this, &s]
        {
            const auto r = s.getBounds();
            repaint(r.getX() - 20, r.getY() - 16, r.getWidth() + 40, r.getHeight() + 34);
            repaint(infoWellRect);
        };
        addAndMakeVisible(s);
        sliderAttachments.push_back(std::make_unique<SliderAttachment>(state, paramId, s));
    };

    bindKnob(inputDriveSlider, NClip::params::inputDrive, "eab354", true, 0.0);
    bindKnob(ceilingSlider,    NClip::params::ceiling,    "e87b4a", false, -0.3);
    bindKnob(kneeSlider,       NClip::params::knee,       "f0a038", false, 15.0);

    bindKnob(lowDriveSlider,   NClip::params::lowDrive,   "e87b4a", true, 0.0);
    bindKnob(midDriveSlider,   NClip::params::midDrive,   "4ea8e8", true, 0.0);
    bindKnob(highDriveSlider,  NClip::params::highDrive,  "42c288", true, 0.0);
    bindKnob(lowXoverSlider,   NClip::params::lowXover,   "e87b4a", false, 160.0);
    bindKnob(highXoverSlider,  NClip::params::highXover,  "42c288", false, 3200.0);

    bindKnob(mixSlider,        NClip::params::mix,        "42c288", false, 100.0);
    bindKnob(outputGainSlider, NClip::params::outputGain, "eab354", true, 0.0);

    // PresetBrowser overlay (added LAST so it sits above all components)
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nClip";
    adapter.filePatterns = "*.xml";
    adapter.getUserDirectory = [] { return getUserPresetDir(); };
    adapter.listPresets = []() -> std::vector<nbundle::PresetEntry>
    {
        std::vector<nbundle::PresetEntry> out;
        for (size_t i = 0; i < NClip::presets::kFactoryPresets.size(); ++i)
        {
            const auto& fp = NClip::presets::kFactoryPresets[i];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(static_cast<int>(i));
            e.name = fp.name;
            e.category = fp.category;
            e.isUser = false;
            e.factoryIndex = static_cast<int>(i);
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
            statusOut = "Failed to load preset.";
            return false;
        }
        processor.setCurrentProgram(entry.factoryIndex);
        currentUserPresetPath.clear();
        statusOut = "Loaded: " + entry.name;
        return true;
    };
    adapter.onSaveAs = [this] { savePresetDialog(); };
    adapter.onInit = [this]
    {
        processor.setCurrentProgram(0);
        currentUserPresetPath.clear();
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
    adapter.onPresetChanged = [this]
    {
        updatePresetDisplay();
        refreshControlStates();
    };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    updatePresetDisplay();
    refreshControlStates();

    setSize(kBaseWidth, kBaseHeight);
    applyUiScale(nbundle::nearestScaleIndex(nbundle::loadSavedUiScale("nClip", 1.0f), kScales), false);
    startTimerHz(30);
}

NClipAudioProcessorEditor::~NClipAudioProcessorEditor()
{
    stopTimer();
    meterBridge.removeMouseListener(this);
    setLookAndFeel(nullptr);
}

void NClipAudioProcessorEditor::mouseDown(const juce::MouseEvent& e)
{
    if (e.eventComponent == &meterBridge)
        processor.getDspMutable().resetPeakHold();
}

juce::File NClipAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nClip")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NClipAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, static_cast<int>(kScales.size()) - 1);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(juce::String(static_cast<int>(std::round(sc * 100.0f))) + "%");
    setScaleFactor(sc);
    setSize(kBaseWidth, kBaseHeight);
    if (persist)
        nbundle::saveUiScale("nClip", sc);
}

void NClipAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nClip Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NClipAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 auto f = fc.getResult();
                                 if (f != juce::File())
                                 {
                                     if (!f.hasFileExtension(".xml"))
                                         f = f.withFileExtension(".xml");
                                     if (safeThis->processor.savePresetToFile(f))
                                     {
                                         safeThis->currentUserPresetPath = f.getFullPathName();
                                         safeThis->updatePresetDisplay();
                                         if (safeThis->presetBrowser != nullptr)
                                             safeThis->presetBrowser->refresh();
                                     }
                                 }
                             });
}

void NClipAudioProcessorEditor::updatePresetDisplay()
{
    if (currentUserPresetPath.isNotEmpty())
    {
        presetDisplay.setContent("USER", processor.getCurrentPresetName(), "User", nbundle::theme::kSky);
        return;
    }
    const int idx = processor.getCurrentProgram();
    juce::String cat;
    if (idx >= 0 && idx < static_cast<int>(NClip::presets::kFactoryPresets.size()))
        cat = nbundle::cleanCategoryName(NClip::presets::kFactoryPresets[static_cast<size_t>(idx)].category);
    presetDisplay.setContent("FACTORY", processor.getCurrentPresetName(), cat, nbundle::theme::kGold);
}

void NClipAudioProcessorEditor::refreshControlStates(bool forceRepaint)
{
    auto& state = processor.getState();
    const bool bypassed  = nbundle::dsp::loadBool(state, NClip::params::bypass, false);
    const int modeIdx    = std::clamp(nbundle::dsp::loadInt(state, NClip::params::clipMode, 0), 0, NClip::params::kModeCount - 1);
    const int osIdx      = std::clamp(nbundle::dsp::loadInt(state, NClip::params::oversampling, 2), 0, NClip::params::kOsCount - 1);
    const int stereoIdx  = std::clamp(nbundle::dsp::loadInt(state, NClip::params::stereoMode, 0), 0, NClip::params::kStereoModeCount - 1);
    const int mbCurveIdx = std::clamp(nbundle::dsp::loadInt(state, NClip::params::mbCurve, 0), 0, NClip::params::kMbCurveCount - 1);

    powerBtn.setToggleState(!bypassed, juce::dontSendNotification);

    for (int i = 0; i < NClip::params::kModeCount; ++i)
        modeBtns[static_cast<size_t>(i)].setToggleState(i == modeIdx, juce::dontSendNotification);

    const bool isMultiband = (modeIdx == 4);
    lowDriveSlider.setEnabled(isMultiband);
    midDriveSlider.setEnabled(isMultiband);
    highDriveSlider.setEnabled(isMultiband);
    lowXoverSlider.setEnabled(isMultiband);
    highXoverSlider.setEnabled(isMultiband);
    mbCurveBtn.setEnabled(isMultiband);
    lowSoloBtn.setEnabled(isMultiband);
    midSoloBtn.setEnabled(isMultiband);
    highSoloBtn.setEnabled(isMultiband);
    lowBypassBtn.setEnabled(isMultiband);
    midBypassBtn.setEnabled(isMultiband);
    highBypassBtn.setEnabled(isMultiband);

    mbCurveBtn.setButtonText(NClip::params::kMbCurveNames[static_cast<size_t>(mbCurveIdx)]);
    stereoModeBtn.setButtonText(NClip::params::kStereoModeShortNames[static_cast<size_t>(stereoIdx)]);
    osBtn.setButtonText(NClip::params::kOsNames[static_cast<size_t>(osIdx)]);

    const bool slotB = processor.isSlotBActive();
    slotABtn.setToggleState(!slotB, juce::dontSendNotification);
    slotBBtn.setToggleState(slotB, juce::dontSendNotification);
    copyABBtn.setButtonText(slotB ? "<" : ">");

    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());

    const bool stateChanged = forceRepaint
        || modeIdx != lastModeIdx || osIdx != lastOsIdx
        || stereoIdx != lastStereoIdx || mbCurveIdx != lastMbCurveIdx
        || bypassed != lastBypassed;

    if (stateChanged)
    {
        lastModeIdx = modeIdx;
        lastOsIdx = osIdx;
        lastStereoIdx = stereoIdx;
        lastMbCurveIdx = mbCurveIdx;
        lastBypassed = bypassed;
        repaint();
    }
}

void NClipAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay != nullptr)
        oledDisplay->updateData(currentMeters);

    meterBridge.setLevels(currentMeters.inPeakDbL, currentMeters.inPeakDbR,
                          currentMeters.outPeakDbL, currentMeters.outPeakDbR,
                          currentMeters.clipDb, true);

    refreshControlStates(false);

    if (std::abs(currentMeters.autoGainDb - lastPaintedMeters.autoGainDb) > 0.05f
        || currentMeters.latencySmp != lastPaintedMeters.latencySmp)
    {
        repaint(infoWellRect);
        lastPaintedMeters = currentMeters;
    }
}

void NClipAudioProcessorEditor::resized()
{
    // Top Header Bar (y = 0..48)
    const int hy = 11;
    const int hh = 26;

    powerBtn.setBounds(154, hy, 28, hh);

    int x = 192;
    prevPresetBtn.setBounds(x, hy, 24, hh); x += 27;
    presetDisplay.setBounds(x, hy, 250, hh); x += 253;
    nextPresetBtn.setBounds(x, hy, 24, hh); x += 28;
    savePresetBtn.setBounds(x, hy, 46, hh); x += 56;

    slotABtn.setBounds(x, hy, 24, hh); x += 26;
    copyABBtn.setBounds(x, hy, 22, hh); x += 24;
    slotBBtn.setBounds(x, hy, 24, hh); x += 34;

    undoBtn.setBounds(x, hy, 44, hh); x += 47;
    redoBtn.setBounds(x, hy, 44, hh);

    // Right-aligned utility controls
    int rx = kBaseWidth - 12;
    scaleBtn.setBounds(rx - 44, hy, 44, hh); rx -= 48;
    osBtn.setBounds(rx - 40, hy, 40, hh); rx -= 44;
    stereoModeBtn.setBounds(rx - 50, hy, 50, hh); rx -= 54;
    autoGainBtn.setBounds(rx - 48, hy, 48, hh); rx -= 52;
    deltaBtn.setBounds(rx - 52, hy, 52, hh);

    // Upper Deck (y = 58..304, h = 246)
    if (oledDisplay != nullptr)
        oledDisplay->setBounds(10, 58, 956, 246);
    meterBridge.setBounds(974, 58, 96, 246);

    // Lower Deck (y = 314..530, h = 216)
    modeCardRect      = { 10, 314, 400, 216 };
    multibandCardRect = { 420, 314, 400, 216 };
    outputCardRect    = { 830, 314, 240, 216 };

    // Card 1: Mode buttons + Strict Ceiling toggle + 3 main knobs
    {
        strictCeilingBtn.setBounds(modeCardRect.getRight() - 68, modeCardRect.getY() + 6, 58, 18);

        const int bx0 = modeCardRect.getX() + 10;
        const int by  = modeCardRect.getY() + 34;
        const int bw  = 72;
        const int gap = 5;
        for (int i = 0; i < NClip::params::kModeCount; ++i)
            modeBtns[static_cast<size_t>(i)].setBounds(bx0 + i * (bw + gap), by, bw, 26);

        const int knobD = 76;
        const int ky = modeCardRect.getY() + 92;
        const int colW = modeCardRect.getWidth() / 3;
        inputDriveSlider.setBounds(modeCardRect.getX() + (colW - knobD) / 2, ky, knobD, knobD);
        ceilingSlider.setBounds(modeCardRect.getX() + colW + (colW - knobD) / 2, ky, knobD, knobD);
        kneeSlider.setBounds(modeCardRect.getX() + 2 * colW + (colW - knobD) / 2, ky, knobD, knobD);
    }

    // Card 2: Multiband Clip (curve selector in header, 3 drive knobs + S/B toggles top row, 2 xover knobs bottom row)
    {
        mbCurveBtn.setBounds(multibandCardRect.getRight() - 64, multibandCardRect.getY() + 6, 54, 18);

        const int d1 = 54;
        const int ky1 = multibandCardRect.getY() + 44;
        const int col3 = multibandCardRect.getWidth() / 3;
        auto layoutBand = [&](int colIdx, juce::Slider& knob, juce::ToggleButton& soloB, juce::ToggleButton& bypB)
        {
            const int cx = multibandCardRect.getX() + colIdx * col3 + col3 / 2 - 10;
            knob.setBounds(cx - d1 / 2, ky1, d1, d1);
            const int bx = cx + d1 / 2 + 5;
            soloB.setBounds(bx, ky1 + 6,  22, 18);
            bypB.setBounds(bx,  ky1 + 28, 22, 18);
        };
        layoutBand(0, lowDriveSlider,  lowSoloBtn,  lowBypassBtn);
        layoutBand(1, midDriveSlider,  midSoloBtn,  midBypassBtn);
        layoutBand(2, highDriveSlider, highSoloBtn, highBypassBtn);

        const int d2 = 54;
        const int ky2 = multibandCardRect.getY() + 136;
        const int col2 = multibandCardRect.getWidth() / 2;
        lowXoverSlider.setBounds(multibandCardRect.getX() + (col2 - d2) / 2, ky2, d2, d2);
        highXoverSlider.setBounds(multibandCardRect.getX() + col2 + (col2 - d2) / 2, ky2, d2, d2);
    }

    // Card 3: Output & Mix (Gain Link toggle in header, 2 large knobs + bottom status well)
    {
        gainLinkBtn.setBounds(outputCardRect.getRight() - 60, outputCardRect.getY() + 6, 50, 18);

        const int knobD = 72;
        const int ky = outputCardRect.getY() + 50;
        const int col2 = outputCardRect.getWidth() / 2;
        mixSlider.setBounds(outputCardRect.getX() + (col2 - knobD) / 2, ky, knobD, knobD);
        outputGainSlider.setBounds(outputCardRect.getX() + col2 + (col2 - knobD) / 2, ky, knobD, knobD);

        infoWellRect = { outputCardRect.getX() + 12, outputCardRect.getY() + 150,
                         outputCardRect.getWidth() - 24, 54 };
    }

    // Preset browser overlay covers entire editor
    if (presetBrowser != nullptr)
        presetBrowser->setBounds(getLocalBounds());
}

void NClipAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;

    // Main Obsidian chassis
    g.fillAll(kBgObsidian);

    // Header Bar surface
    g.setColour(kBgHeader);
    g.fillRect(0, 0, getWidth(), 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(48, 0.0f, static_cast<float>(getWidth()));

    // Brand Badge
    drawBrandBadge(g, { 12, 4, 136, 40 }, "nClip", "MASTERING CLIPPER");

    // Lower Deck Cards
    const int modeIdx = std::clamp(nbundle::dsp::loadInt(processor.getState(), NClip::params::clipMode, 0),
                                   0, NClip::params::kModeCount - 1);
    const bool isMulti = (modeIdx == 4);

    nbundle::drawCard(g, modeCardRect, "CLIP MODE & CEILING", kGold);
    nbundle::drawCard(g, multibandCardRect, "MULTIBAND CLIP", isMulti ? kSky : kCardBorder);
    nbundle::drawCard(g, outputCardRect, "OUTPUT & MIX", kEmerald);

    // Subtle status pill on Multiband card header (positioned left of mbCurveBtn)
    {
        const juce::Rectangle<float> pill(static_cast<float>(multibandCardRect.getRight() - 144),
                                          static_cast<float>(multibandCardRect.getY() + 7), 74.0f, 16.0f);
        g.setColour((isMulti ? kSky : kTextDim).withAlpha(isMulti ? 0.18f : 0.10f));
        g.fillRoundedRectangle(pill, 3.0f);
        g.setColour((isMulti ? kSky : kTextDim).withAlpha(0.55f));
        g.drawRoundedRectangle(pill, 3.0f, 0.8f);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(isMulti ? kSky.brighter(0.2f) : kTextDim);
        g.drawText(isMulti ? "LR4 ACTIVE" : "LR4 3-BAND", pill, juce::Justification::centred);
    }

    // Knob labels & value readouts
    nbundle::drawKnobReadout(g, inputDriveSlider, "INPUT DRIVE", nbundle::fmtDb(inputDriveSlider.getValue(), true));
    nbundle::drawKnobReadout(g, ceilingSlider,    "CEILING",     juce::String(ceilingSlider.getValue(), 2) + " dBFS");
    nbundle::drawKnobReadout(g, kneeSlider,       "KNEE",        nbundle::fmtPct(kneeSlider.getValue()));

    nbundle::drawKnobReadout(g, lowDriveSlider,   "LOW DRIVE",   nbundle::fmtDb(lowDriveSlider.getValue(), true));
    nbundle::drawKnobReadout(g, midDriveSlider,   "MID DRIVE",   nbundle::fmtDb(midDriveSlider.getValue(), true));
    nbundle::drawKnobReadout(g, highDriveSlider,  "HIGH DRIVE",  nbundle::fmtDb(highDriveSlider.getValue(), true));
    nbundle::drawKnobReadout(g, lowXoverSlider,   "LOW XOVER",   nbundle::fmtFreq(lowXoverSlider.getValue()));
    nbundle::drawKnobReadout(g, highXoverSlider,  "HIGH XOVER",  nbundle::fmtFreq(highXoverSlider.getValue()));

    nbundle::drawKnobReadout(g, mixSlider,        "MIX",         nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputGainSlider, "OUTPUT",      nbundle::fmtDb(outputGainSlider.getValue(), true));

    // Output Card Info Well
    {
        const auto r = infoWellRect.toFloat();
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(r.reduced(0.5f), 5.0f, 1.0f);

        auto& st = processor.getState();
        const bool autoOn  = nbundle::dsp::loadBool(st, NClip::params::autoGain, false);
        const bool linkOn  = nbundle::dsp::loadBool(st, NClip::params::gainLink, false);
        const bool deltaOn = nbundle::dsp::loadBool(st, NClip::params::delta, false);
        const int osIdx    = std::clamp(nbundle::dsp::loadInt(st, NClip::params::oversampling, 2), 0, NClip::params::kOsCount - 1);

        auto row1 = infoWellRect.reduced(10, 6);
        auto row2 = row1.removeFromBottom(row1.getHeight() / 2);

        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("OVERSAMPLING", row1, juce::Justification::centredLeft);
        g.setColour(kGold);
        g.drawText(juce::String(NClip::params::kOsNames[static_cast<size_t>(osIdx)])
                       + "  (" + juce::String(currentMeters.latencySmp) + " smp)",
                   row1, juce::Justification::centredRight);

        g.setColour(kTextMuted);
        g.drawText(deltaOn ? "MONITOR" : (autoOn ? "AUTO-GAIN" : (linkOn ? "GAIN LINK" : "AUTO-GAIN")),
                   row2, juce::Justification::centredLeft);
        if (deltaOn)
        {
            g.setColour(kCoral);
            g.drawText("CLIPPED PEAKS ONLY", row2, juce::Justification::centredRight);
        }
        else if (autoOn)
        {
            g.setColour(kEmerald);
            g.drawText("1:1  " + nbundle::fmtDb(currentMeters.autoGainDb, true), row2, juce::Justification::centredRight);
        }
        else if (linkOn)
        {
            const double drv = static_cast<double>(nbundle::dsp::loadFloat(st, NClip::params::inputDrive, 0.0f));
            g.setColour(kGold);
            g.drawText("1:1  " + nbundle::fmtDb(-drv, true), row2, juce::Justification::centredRight);
        }
        else
        {
            g.setColour(kTextDim);
            g.drawText("OFF (MANUAL)", row2, juce::Justification::centredRight);
        }
    }
}

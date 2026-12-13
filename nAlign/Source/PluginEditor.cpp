#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseW = 960;
constexpr int kBaseH = 540;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

juce::String fmtSignedMs(double ms)
{
    const juce::String sign = (ms > 0.005) ? "+" : "";
    return sign + juce::String(ms, 2) + " ms";
}

juce::String fmtSignedSamples(double smpl)
{
    const juce::String sign = (smpl > 0.02) ? "+" : "";
    return sign + juce::String(smpl, 1) + " smpl";
}

juce::String fmtSignedDeg(double deg)
{
    const juce::String sign = (deg > 0.05) ? "+" : "";
    return sign + juce::String(deg, 1) + " deg";
}
} // namespace

//==============================================================================
// AlignOledDisplay
//==============================================================================
AlignOledDisplay::AlignOledDisplay(NAlignAudioProcessor& proc)
    : processor(proc)
{
}

void AlignOledDisplay::updateData(const NAlign::MeterSnapshot& meters)
{
    latestMeters = meters;
    corrCurve = processor.getDsp().getCorrelationCurve();
    processor.getDsp().getPhaseScope(scopeRef, scopeTgt);
    processor.getDsp().getWaveformSnapshot(waveRef, waveTgt);
    repaint();
}

void AlignOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();

    // Recessed OLED well
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(b, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(b.reduced(0.5f), 7.0f, 1.0f);

    auto& apvts = processor.getState();
    const int mode = nbundle::dsp::loadInt(apvts, NAlign::params::kMode, 0);
    const double delayMs = static_cast<double>(nbundle::dsp::loadFloat(apvts, NAlign::params::kDelayMs, 0.0f));
    const double fineSamples = static_cast<double>(nbundle::dsp::loadFloat(apvts, NAlign::params::kFineSamples, 0.0f));
    const double totalDelayMs = delayMs + (fineSamples / std::max(8000.0, latestMeters.sampleRate)) * 1000.0;

    // Top OLED status strip (y = 8..28)
    {
        const juce::String modeStr = (mode == 0)
            ? "MODE: STEREO L/R (REF L -> TGT R)"
            : (latestMeters.extSidechainActive ? "MODE: EXT SIDECHAIN (ACTIVE)" : "MODE: EXT SIDECHAIN (NO SC)");
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(mode == 1 && !latestMeters.extSidechainActive ? kAmber : kGold);
        g.drawText(modeStr, 14, 8, 320, 18, juce::Justification::centredLeft);

        juce::String detStr = "DETECTOR: WAITING FOR SIGNAL";
        juce::Colour detCol = kTextMuted;
        if (latestMeters.detectorValid)
        {
            detStr = "SUGGESTED: " + fmtSignedMs(latestMeters.suggestedDelayMs)
                   + "   |   POLARITY: " + (latestMeters.suggestedPolarity ? "INVERT" : "NORMAL");
            detCol = kEmerald;
        }
        g.setColour(detCol);
        g.drawText(detStr, 340, 8, getWidth() - 354, 18, juce::Justification::centredRight);

        g.setColour(kCardBorder.withAlpha(0.7f));
        g.drawHorizontalLine(30, 10.0f, b.getWidth() - 10.0f);
    }

    const juce::Rectangle<float> corrPlot(16.0f, 40.0f, 328.0f, b.getHeight() - 56.0f);
    const juce::Rectangle<float> meterZone(354.0f, 40.0f, 96.0f, b.getHeight() - 56.0f);
    const juce::Rectangle<float> waveZone(460.0f, 40.0f, 206.0f, b.getHeight() - 56.0f);
    const juce::Rectangle<float> scopeZone(676.0f, 40.0f, b.getWidth() - 690.0f, b.getHeight() - 56.0f);

    // 1) Cross-Correlation vs Lag Plot
    {
        g.setColour(kBgObsidian.withAlpha(0.65f));
        g.fillRoundedRectangle(corrPlot, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(corrPlot, 5.0f, 1.0f);

        const auto inner = corrPlot.reduced(10.0f, 20.0f);
        const float midY = inner.getCentreY();
        const float midX = inner.getCentreX();

        // Grid lines (-1, 0, +1) and (-20, -10, 0, +10, +20 ms)
        g.setColour(kCardBorder.withAlpha(0.55f));
        g.drawHorizontalLine(static_cast<int>(midY), inner.getX(), inner.getRight());
        g.drawVerticalLine(static_cast<int>(midX), inner.getY(), inner.getBottom());

        for (float msTick : { -10.0f, 10.0f })
        {
            const float tx = inner.getX() + ((msTick + 20.0f) / 40.0f) * inner.getWidth();
            g.setColour(kCardBorder.withAlpha(0.35f));
            g.drawVerticalLine(static_cast<int>(tx), inner.getY(), inner.getBottom());
        }

        // Correlation curve
        juce::Path curvePath;
        for (int i = 0; i < NAlign::Processor::kCorrCurvePoints; ++i)
        {
            const float normX = static_cast<float>(i) / static_cast<float>(NAlign::Processor::kCorrCurvePoints - 1);
            const float px = inner.getX() + normX * inner.getWidth();
            const float val = std::clamp(corrCurve[static_cast<size_t>(i)], -1.0f, 1.0f);
            const float py = midY - val * (inner.getHeight() * 0.46f);
            if (i == 0)
                curvePath.startNewSubPath(px, py);
            else
                curvePath.lineTo(px, py);
        }

        g.setColour(kSky.withAlpha(0.92f));
        g.strokePath(curvePath, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Current applied delay marker
        const float curNorm = std::clamp((static_cast<float>(totalDelayMs) + 20.0f) / 40.0f, 0.0f, 1.0f);
        const float curX = inner.getX() + curNorm * inner.getWidth();
        g.setColour(kGold);
        g.drawLine(curX, inner.getY(), curX, inner.getBottom(), 1.6f);

        // Suggested peak marker
        if (latestMeters.detectorValid)
        {
            const float sugNorm = std::clamp((latestMeters.suggestedDelayMs + 20.0f) / 40.0f, 0.0f, 1.0f);
            const float sugX = inner.getX() + sugNorm * inner.getWidth();
            g.setColour(kEmerald);
            g.drawLine(sugX, inner.getY(), sugX, inner.getBottom(), 1.2f);
            g.fillEllipse(sugX - 3.5f, inner.getY() - 2.0f, 7.0f, 7.0f);
        }

        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("CROSS-CORRELATION (-20..+20 ms)", corrPlot.getX() + 10.0f, corrPlot.getY() + 3.0f,
                   corrPlot.getWidth() - 20.0f, 14.0f, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(kTextDim);
        g.drawText("-20ms", static_cast<int>(inner.getX()), static_cast<int>(corrPlot.getBottom() - 15.0f), 40, 12, juce::Justification::centredLeft);
        g.drawText("0ms", static_cast<int>(midX - 18.0f), static_cast<int>(corrPlot.getBottom() - 15.0f), 36, 12, juce::Justification::centred);
        g.drawText("+20ms", static_cast<int>(inner.getRight() - 42.0f), static_cast<int>(corrPlot.getBottom() - 15.0f), 42, 12, juce::Justification::centredRight);
    }

    // 2) Before / After Correlation Meters
    {
        g.setColour(kBgObsidian.withAlpha(0.65f));
        g.fillRoundedRectangle(meterZone, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(meterZone, 5.0f, 1.0f);

        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("CORRELATION", meterZone.getX() + 4.0f, meterZone.getY() + 4.0f,
                   meterZone.getWidth() - 8.0f, 13.0f, juce::Justification::centred);

        auto drawCorrBar = [&](float xCenter, const juce::String& lbl, float val)
        {
            const float barW = 14.0f;
            const float top = meterZone.getY() + 24.0f;
            const float barH = meterZone.getHeight() - 56.0f;
            const juce::Rectangle<float> barR(xCenter - barW * 0.5f, top, barW, barH);

            g.setColour(kCtrlBg);
            g.fillRoundedRectangle(barR, 3.0f);

            const float midY = barR.getCentreY();
            const float clamped = std::clamp(val, -1.0f, 1.0f);
            const float fillH = std::abs(clamped) * (barH * 0.5f);
            const float fillY = (clamped >= 0.0f) ? (midY - fillH) : midY;

            const juce::Colour col = (clamped >= 0.5f) ? kEmerald : (clamped >= 0.0f ? kGold : kRedAlert);
            g.setColour(col);
            g.fillRoundedRectangle(barR.getX() + 2.0f, fillY, barW - 4.0f, std::max(2.0f, fillH), 2.0f);

            g.setColour(kCardBorder);
            g.drawHorizontalLine(static_cast<int>(midY), barR.getX(), barR.getRight());

            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.setColour(kTextMuted);
            g.drawText(lbl, static_cast<int>(xCenter - 22), static_cast<int>(barR.getBottom() + 3.0f), 44, 12, juce::Justification::centred);

            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
            g.setColour(col);
            g.drawText(juce::String(clamped, 2), static_cast<int>(xCenter - 22), static_cast<int>(barR.getBottom() + 15.0f), 44, 12, juce::Justification::centred);
        };

        drawCorrBar(meterZone.getX() + meterZone.getWidth() * 0.30f, "BEFORE", latestMeters.correlationBefore);
        drawCorrBar(meterZone.getX() + meterZone.getWidth() * 0.70f, "AFTER",  latestMeters.correlationAfter);
    }

    // 3) Live Time-Domain Waveform Overlay (128-sample aligned Ref Cyan vs Target Gold)
    {
        g.setColour(kBgObsidian.withAlpha(0.65f));
        g.fillRoundedRectangle(waveZone, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(waveZone, 5.0f, 1.0f);

        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("WAVEFORM", waveZone.getX() + 8.0f, waveZone.getY() + 3.0f,
                   90.0f, 14.0f, juce::Justification::centredLeft);

        // Legend: REF (Cyan) | TGT (Gold)
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kCyan);
        g.drawText("REF", waveZone.getRight() - 62.0f, waveZone.getY() + 3.0f, 26.0f, 14.0f, juce::Justification::centredRight);
        g.setColour(kGold);
        g.drawText("TGT", waveZone.getRight() - 32.0f, waveZone.getY() + 3.0f, 24.0f, 14.0f, juce::Justification::centredRight);

        const auto inner = waveZone.reduced(8.0f, 20.0f);
        const float midY = inner.getCentreY();

        g.setColour(kCardBorder.withAlpha(0.55f));
        g.drawHorizontalLine(static_cast<int>(midY), inner.getX(), inner.getRight());
        g.setColour(kCardBorder.withAlpha(0.28f));
        g.drawHorizontalLine(static_cast<int>(midY - inner.getHeight() * 0.25f), inner.getX(), inner.getRight());
        g.drawHorizontalLine(static_cast<int>(midY + inner.getHeight() * 0.25f), inner.getX(), inner.getRight());

        float peak = 0.05f;
        for (int i = 0; i < NAlign::Processor::kWaveformSize; ++i)
        {
            peak = std::max(peak, std::abs(waveRef[static_cast<size_t>(i)]));
            peak = std::max(peak, std::abs(waveTgt[static_cast<size_t>(i)]));
        }
        const float scaleY = (inner.getHeight() * 0.44f) / peak;

        juce::Path refPath, tgtPath;
        for (int i = 0; i < NAlign::Processor::kWaveformSize; ++i)
        {
            const float normX = static_cast<float>(i) / static_cast<float>(NAlign::Processor::kWaveformSize - 1);
            const float px = inner.getX() + normX * inner.getWidth();
            const float pyRef = midY - waveRef[static_cast<size_t>(i)] * scaleY;
            const float pyTgt = midY - waveTgt[static_cast<size_t>(i)] * scaleY;
            if (i == 0)
            {
                refPath.startNewSubPath(px, pyRef);
                tgtPath.startNewSubPath(px, pyTgt);
            }
            else
            {
                refPath.lineTo(px, pyRef);
                tgtPath.lineTo(px, pyTgt);
            }
        }

        g.setColour(kCyan.withAlpha(0.88f));
        g.strokePath(refPath, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(kGold.withAlpha(0.90f));
        g.strokePath(tgtPath, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 4) Live Phase Scope (Lissajous XY rotated 45 deg)
    {
        g.setColour(kBgObsidian.withAlpha(0.65f));
        g.fillRoundedRectangle(scopeZone, 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(scopeZone, 5.0f, 1.0f);

        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("PHASE SCOPE", scopeZone.getX() + 8.0f, scopeZone.getY() + 3.0f,
                   scopeZone.getWidth() - 16.0f, 14.0f, juce::Justification::centredLeft);

        const float side = std::min(scopeZone.getWidth() - 24.0f, scopeZone.getHeight() - 26.0f);
        const float cx = scopeZone.getCentreX();
        const float cy = scopeZone.getCentreY() + 6.0f;
        const float rad = side * 0.5f;

        g.setColour(kCardBorder.withAlpha(0.6f));
        g.drawEllipse(cx - rad, cy - rad, side, side, 1.0f);
        g.drawLine(cx - rad, cy, cx + rad, cy, 0.8f);
        g.drawLine(cx, cy - rad, cx, cy + rad, 0.8f);

        // Find peak to auto-scale scope cleanly
        float peak = 0.05f;
        for (int i = 0; i < NAlign::Processor::kScopeSize; ++i)
        {
            peak = std::max(peak, std::abs(scopeRef[static_cast<size_t>(i)]));
            peak = std::max(peak, std::abs(scopeTgt[static_cast<size_t>(i)]));
        }
        const float gain = 0.78f / peak;

        juce::Path scopePath;
        for (int i = 0; i < NAlign::Processor::kScopeSize; ++i)
        {
            const float r = scopeRef[static_cast<size_t>(i)] * gain;
            const float t = scopeTgt[static_cast<size_t>(i)] * gain;
            // 45 deg rotation: x = (r - t) * 0.707, y = (r + t) * 0.707 (vertical = in-phase)
            const float px = cx + (r - t) * 0.7071f * rad;
            const float py = cy - (r + t) * 0.7071f * rad;
            if (i == 0)
                scopePath.startNewSubPath(px, py);
            else
                scopePath.lineTo(px, py);
        }

        g.setColour(kGold.withAlpha(0.85f));
        g.strokePath(scopePath, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

//==============================================================================
// NAlignAudioProcessorEditor
//==============================================================================
NAlignAudioProcessorEditor::NAlignAudioProcessorEditor(NAlignAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);

    auto& apvts = processor.getState();

    // Header
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NAlign::params::kPower, powerBtn);
    addAndMakeVisible(powerBtn);

    prevPresetBtn.onClick = [this]
    {
        const int cur = processor.getCurrentProgram();
        const int total = processor.getNumPrograms();
        processor.setCurrentProgram((cur - 1 + total) % total);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
    };
    addAndMakeVisible(prevPresetBtn);

    nextPresetBtn.onClick = [this]
    {
        const int cur = processor.getCurrentProgram();
        const int total = processor.getNumPrograms();
        processor.setCurrentProgram((cur + 1) % total);
        currentUserPresetPath.clear();
        updatePresetDisplay();
        refreshControlStates();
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

    slotABtn.getProperties().set("accent", "eab354");
    slotABtn.onClick = [this]
    {
        processor.selectSlot(false);
        refreshControlStates();
    };
    addAndMakeVisible(slotABtn);

    copyABBtn.onClick = [this]
    {
        processor.copyActiveToInactive();
        refreshControlStates();
    };
    addAndMakeVisible(copyABBtn);

    slotBBtn.getProperties().set("accent", "4ea8e8");
    slotBBtn.onClick = [this]
    {
        processor.selectSlot(true);
        refreshControlStates();
    };
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this]
    {
        processor.getUndoManager().undo();
        refreshControlStates();
    };
    addAndMakeVisible(undoBtn);

    redoBtn.onClick = [this]
    {
        processor.getUndoManager().redo();
        refreshControlStates();
    };
    addAndMakeVisible(redoBtn);

    autoAlignBtn.getProperties().set("accent", "eab354");
    autoAlignBtn.getProperties().set("solidOn", true);
    autoAlignBtn.setToggleState(true, juce::dontSendNotification);
    autoAlignBtn.onClick = [this]
    {
        processor.applyAutoAlign();
        refreshControlStates();
    };
    addAndMakeVisible(autoAlignBtn);

    autoTrackBtn.getProperties().set("accent", "42c288");
    autoTrackAtt = std::make_unique<ButtonAttachment>(apvts, NAlign::params::kAutoTrack, autoTrackBtn);
    addAndMakeVisible(autoTrackBtn);

    resetBtn.onClick = [this]
    {
        processor.getUndoManager().beginNewTransaction("Reset Alignment");
        nbundle::dsp::setParamPlain(processor.getState(), NAlign::params::kDelayMs, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NAlign::params::kFineSamples, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NAlign::params::kInvert, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NAlign::params::kPhaseDeg, 0.0f);
        nbundle::dsp::setParamPlain(processor.getState(), NAlign::params::kLowPhaseDeg, 0.0f);
        refreshControlStates();
    };
    addAndMakeVisible(resetBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<AlignOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    auto initKnob = [this](juce::Slider& s, const juce::String& accentHex, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        s.onValueChange = [this] { repaint(); };
        addAndMakeVisible(s);
    };

    // Card 1: Time & Polarity
    for (int i = 0; i < NAlign::params::kModeCount; ++i)
    {
        auto& b = modeBtns[static_cast<size_t>(i)];
        b.setButtonText(NAlign::params::kModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NAlign::params::kMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    invertBtn.getProperties().set("accent", "e87b4a");
    invertAtt = std::make_unique<ButtonAttachment>(apvts, NAlign::params::kInvert, invertBtn);
    addAndMakeVisible(invertBtn);

    initKnob(delayMsSlider,     "eab354", 0.0, true);
    initKnob(fineSamplesSlider, "4ea8e8", 0.0, true);

    delayMsAtt     = std::make_unique<SliderAttachment>(apvts, NAlign::params::kDelayMs, delayMsSlider);
    fineSamplesAtt = std::make_unique<SliderAttachment>(apvts, NAlign::params::kFineSamples, fineSamplesSlider);

    // Card 2: Phase Rotation & Output
    initKnob(phaseDegSlider,    "4ea8e8", 0.0,   false);
    initKnob(phaseFreqSlider,   "42b8d4", 250.0, false);
    initKnob(lowPhaseDegSlider, "e87b4a", 0.0,   true);
    initKnob(lowXoverHzSlider,  "c78cff", 160.0, false);
    initKnob(mixSlider,         "eab354", 100.0, false);
    initKnob(trimDbSlider,      "42c288", 0.0,   true);

    phaseDegAtt    = std::make_unique<SliderAttachment>(apvts, NAlign::params::kPhaseDeg, phaseDegSlider);
    phaseFreqAtt   = std::make_unique<SliderAttachment>(apvts, NAlign::params::kPhaseFreq, phaseFreqSlider);
    lowPhaseDegAtt = std::make_unique<SliderAttachment>(apvts, NAlign::params::kLowPhaseDeg, lowPhaseDegSlider);
    lowXoverHzAtt  = std::make_unique<SliderAttachment>(apvts, NAlign::params::kLowXoverHz, lowXoverHzSlider);
    mixAtt         = std::make_unique<SliderAttachment>(apvts, NAlign::params::kMix, mixSlider);
    trimDbAtt      = std::make_unique<SliderAttachment>(apvts, NAlign::params::kTrimDb, trimDbSlider);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nAlign";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& pr = NAlign::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = pr.name;
            e.category = pr.category;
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
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NAlignAudioProcessorEditor::~NAlignAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NAlignAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nAlign")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NAlignAudioProcessorEditor::applyUiScale(int newScaleIndex)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setTransform(juce::AffineTransform::scale(s));
    setSize(juce::roundToInt(kBaseW * s), juce::roundToInt(kBaseH * s));
}

void NAlignAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nAlign Preset", getUserPresetDir(), "*.xml");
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
                    updatePresetDisplay();
                    if (presetBrowser) presetBrowser->refresh();
                }
            }
        });
}

void NAlignAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NAlignAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const int mode = nbundle::dsp::loadInt(apvts, NAlign::params::kMode, 0);
    for (int i = 0; i < NAlign::params::kModeCount; ++i)
        modeBtns[static_cast<size_t>(i)].setToggleState(i == mode, juce::dontSendNotification);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NAlignAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          0.0f, false);
    refreshControlStates();
    repaint();
}

void NAlignAudioProcessorEditor::resized()
{
    // Header Bar (y=0..48)
    powerBtn.setBounds(134, 11, 26, 26);
    prevPresetBtn.setBounds(166, 11, 24, 26);
    presetDisplay.setBounds(192, 10, 206, 28);
    nextPresetBtn.setBounds(400, 11, 24, 26);
    savePresetBtn.setBounds(428, 11, 42, 26);

    slotABtn.setBounds(478, 11, 22, 26);
    copyABBtn.setBounds(502, 11, 20, 26);
    slotBBtn.setBounds(524, 11, 22, 26);
    undoBtn.setBounds(554, 11, 40, 26);
    redoBtn.setBounds(596, 11, 40, 26);

    autoAlignBtn.setBounds(644, 11, 90, 26);
    autoTrackBtn.setBounds(738, 11, 92, 26);
    resetBtn.setBounds(838, 11, 50, 26);
    scaleBtn.setBounds(894, 11, 52, 26);

    // Upper Deck (y=56..268)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 850, 212);
    meterBridge.setBounds(870, 56, 78, 212);

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size = 58)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    // Card 1: Time & Polarity (x=12..474, y=278..528)
    modeBtns[0].setBounds(24, 312, 138, 26);
    modeBtns[1].setBounds(168, 312, 138, 26);
    invertBtn.setBounds(322, 312, 138, 26);

    placeKnob(delayMsSlider,     105, 372, 58);
    placeKnob(fineSamplesSlider, 243, 372, 58);

    // Card 2: Phase Rotation & Output (x=486..948, y=278..528)
    placeKnob(phaseDegSlider,    530, 358, 52);
    placeKnob(phaseFreqSlider,   604, 358, 52);
    placeKnob(lowPhaseDegSlider, 678, 358, 52);
    placeKnob(lowXoverHzSlider,  752, 358, 52);
    placeKnob(mixSlider,         826, 358, 52);
    placeKnob(trimDbSlider,      900, 358, 52);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NAlignAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 12, 4, 116, 40 }, "nAlign", "PHASE + TIME");

    // Cards
    nbundle::drawCard(g, { 12,  278, 462, 250 }, "TIME & POLARITY",          kGold);
    nbundle::drawCard(g, { 486, 278, 462, 250 }, "PHASE ROTATION & OUTPUT",  kSky);

    // Card 1 Knob Readouts
    nbundle::drawKnobReadout(g, delayMsSlider,     "DELAY",        fmtSignedMs(delayMsSlider.getValue()));
    nbundle::drawKnobReadout(g, fineSamplesSlider, "FINE SAMPLES", fmtSignedSamples(fineSamplesSlider.getValue()));

    // Card 1 Total Delay / Polarity Summary Well
    {
        const juce::Rectangle<int> sumBox(322, 360, 138, 92);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(sumBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(sumBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        const double sr = std::max(8000.0, currentMeters.sampleRate);
        const double totalMs = delayMsSlider.getValue() + (fineSamplesSlider.getValue() / sr) * 1000.0;
        const double totalSmpl = delayMsSlider.getValue() * (sr * 0.001) + fineSamplesSlider.getValue();
        const bool inv = invertBtn.getToggleState();

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("TOTAL OFFSET", sumBox.getX() + 8, sumBox.getY() + 8, sumBox.getWidth() - 16, 12, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        g.setColour(kGold);
        g.drawText(fmtSignedMs(totalMs), sumBox.getX() + 8, sumBox.getY() + 22, sumBox.getWidth() - 16, 18, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.setColour(kSky);
        g.drawText(fmtSignedSamples(totalSmpl), sumBox.getX() + 8, sumBox.getY() + 42, sumBox.getWidth() - 16, 14, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(inv ? kCoral : kEmerald);
        g.drawText(inv ? "POL: INVERTED 180" : "POL: NORMAL 0", sumBox.getX() + 8, sumBox.getY() + 66, sumBox.getWidth() - 16, 14, juce::Justification::centredLeft);
    }

    // Card 1 Bottom Status Well
    {
        const juce::Rectangle<int> infoBox(24, 476, 438, 38);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(infoBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(infoBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        const int mode = nbundle::dsp::loadInt(processor.getState(), NAlign::params::kMode, 0);
        const juce::String routeText = (mode == 0)
            ? "ROUTING: REF = LEFT CH   |   ALIGNED = RIGHT CH"
            : "ROUTING: REF = EXT SIDECHAIN   |   ALIGNED = MAIN L/R";
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawFittedText(routeText, infoBox.reduced(10, 2), juce::Justification::centredLeft, 1, 0.85f);
    }

    // Card 2 Knob Readouts
    nbundle::drawKnobReadout(g, phaseDegSlider,    "PHASE",  juce::String(phaseDegSlider.getValue(), 1) + " deg");
    nbundle::drawKnobReadout(g, phaseFreqSlider,   "FREQ",   nbundle::fmtFreq(phaseFreqSlider.getValue()));
    nbundle::drawKnobReadout(g, lowPhaseDegSlider, "LOW PH", fmtSignedDeg(lowPhaseDegSlider.getValue()));
    nbundle::drawKnobReadout(g, lowXoverHzSlider,  "XOVER",  nbundle::fmtFreq(lowXoverHzSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,         "MIX",    nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, trimDbSlider,      "TRIM",   nbundle::fmtDb(trimDbSlider.getValue()));

    // Card 2 Bottom Status Well
    {
        const juce::Rectangle<int> apBox(498, 466, 438, 48);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(apBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(apBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(kSky);
        g.drawText("MULTI-BAND ALL-PASS PHASE NETWORK (LR4 @ " + nbundle::fmtFreq(lowXoverHzSlider.getValue()) + ")",
                   apBox.getX() + 10, apBox.getY() + 7, apBox.getWidth() - 20, 15, juce::Justification::centredLeft);

        const juce::String detail = "Full: -" + juce::String(phaseDegSlider.getValue(), 1) + " deg @ " + nbundle::fmtFreq(phaseFreqSlider.getValue())
            + "   |   Low: " + fmtSignedDeg(lowPhaseDegSlider.getValue()) + " < " + nbundle::fmtFreq(lowXoverHzSlider.getValue());
        g.setFont(juce::Font(juce::FontOptions(9.5f)));
        g.setColour(kTextMuted);
        g.drawText(detail, apBox.getX() + 10, apBox.getY() + 24, apBox.getWidth() - 20, 15, juce::Justification::centredLeft);
    }
}

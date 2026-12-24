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
    const int detectMode = nbundle::dsp::loadInt(apvts, NAlign::params::kDetectMode, 0);
    const bool pdcOn = nbundle::dsp::loadBool(apvts, NAlign::params::kPdcMode, false);
    const double delayMs = static_cast<double>(nbundle::dsp::loadFloat(apvts, NAlign::params::kDelayMs, 0.0f));
    const double fineSamples = static_cast<double>(nbundle::dsp::loadFloat(apvts, NAlign::params::kFineSamples, 0.0f));
    const double totalDelayMs = delayMs + (fineSamples / std::max(8000.0, latestMeters.sampleRate)) * 1000.0;

    // Top OLED status strip (y = 8..28)
    {
        const juce::String modeStr = (mode == 0)
            ? "MODE: STEREO L/R"
            : (latestMeters.extSidechainActive ? "MODE: EXT SIDECHAIN (ACTIVE)" : "MODE: EXT SIDECHAIN (NO SC)");
        const juce::String statusStr = modeStr + "  |  " + (pdcOn ? "PDC +/-20ms" : "ZERO LAT")
            + "  |  " + (detectMode == 0 ? "GCC-PHAT" : "BROADBAND");
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(mode == 1 && !latestMeters.extSidechainActive ? kAmber : kGold);
        g.drawText(statusStr, 14, 8, 430, 18, juce::Justification::centredLeft);

        juce::String detStr = "DETECTOR: WAITING FOR SIGNAL";
        juce::Colour detCol = kTextMuted;
        if (latestMeters.detectorValid)
        {
            detStr = "SUGGESTED: " + fmtSignedMs(latestMeters.suggestedDelayMs)
                   + "   |   POLARITY: " + (latestMeters.suggestedPolarity ? "INVERT" : "NORMAL");
            detCol = kEmerald;
        }
        g.setColour(detCol);
        g.drawText(detStr, 450, 8, getWidth() - 464, 18, juce::Justification::centredRight);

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
        const juce::String corrTitle = (detectMode == 0)
            ? "FFT GCC-PHAT (-20..+20 ms)"
            : "CROSS-CORRELATION (-20..+20 ms)";
        g.drawText(corrTitle, corrPlot.getX() + 10.0f, corrPlot.getY() + 3.0f,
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

    pdcModeBtn.getProperties().set("accent", "eab354");
    pdcModeAtt = std::make_unique<ButtonAttachment>(apvts, NAlign::params::kPdcMode, pdcModeBtn);
    addAndMakeVisible(pdcModeBtn);

    autoAlignBtn.getProperties().set("accent", "eab354");
    autoAlignBtn.getProperties().set("solidOn", true);
    autoAlignBtn.setToggleState(true, juce::dontSendNotification);
    autoAlignBtn.onClick = [this]
    {
        processor.applyAutoAlign();
        refreshControlStates();
    };
    addAndMakeVisible(autoAlignBtn);

    autoPhaseBtn.getProperties().set("accent", "4ea8e8");
    autoPhaseBtn.getProperties().set("solidOn", true);
    autoPhaseBtn.setToggleState(true, juce::dontSendNotification);
    autoPhaseBtn.onClick = [this]
    {
        processor.applyAutoPhase();
        refreshControlStates();
    };
    addAndMakeVisible(autoPhaseBtn);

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

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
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

    // Card 1: Time, Polarity & Detector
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

    detectModeBtn.getProperties().set("accent", "42b8d4");
    detectModeBtn.onClick = [this]
    {
        const int cur = nbundle::dsp::loadInt(processor.getState(), NAlign::params::kDetectMode, 0);
        nbundle::dsp::setParamPlain(processor.getState(), NAlign::params::kDetectMode, static_cast<float>(1 - cur));
        refreshControlStates();
    };
    addAndMakeVisible(detectModeBtn);

    invertBtn.getProperties().set("accent", "e87b4a");
    invertAtt = std::make_unique<ButtonAttachment>(apvts, NAlign::params::kInvert, invertBtn);
    addAndMakeVisible(invertBtn);

    initKnob(delayMsSlider,     "eab354", 0.0,     true);
    initKnob(fineSamplesSlider, "4ea8e8", 0.0,     true);
    initKnob(focusHpfSlider,    "42b8d4", 20.0,    false);
    initKnob(focusLpfSlider,    "c78cff", 20000.0, false);

    delayMsAtt     = std::make_unique<SliderAttachment>(apvts, NAlign::params::kDelayMs, delayMsSlider);
    fineSamplesAtt = std::make_unique<SliderAttachment>(apvts, NAlign::params::kFineSamples, fineSamplesSlider);
    focusHpfAtt    = std::make_unique<SliderAttachment>(apvts, NAlign::params::kFocusHpf, focusHpfSlider);
    focusLpfAtt    = std::make_unique<SliderAttachment>(apvts, NAlign::params::kFocusLpf, focusLpfSlider);

    // Card 2: Phase Rotation, Monitor & Output
    for (int i = 0; i < NAlign::params::kMonitorModeCount; ++i)
    {
        auto& b = monitorBtns[static_cast<size_t>(i)];
        b.setButtonText(NAlign::params::kMonitorModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", i == 0 ? "eab354" : (i == 1 ? "42c288" : (i == 2 ? "4ea8e8" : "e87b4a")));
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NAlign::params::kMonitorMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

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

    const float savedScale = nbundle::loadSavedUiScale("nAlign", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseW, kBaseH);
    applyUiScale(scaleIndex, false);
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

void NAlignAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    if (persist)
        nbundle::saveUiScale("nAlign", s);
}

void NAlignAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nAlign Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NAlignAudioProcessorEditor> safeThis(this);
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

    const bool pdcOn = nbundle::dsp::loadBool(apvts, NAlign::params::kPdcMode, false);
    pdcModeBtn.setButtonText(pdcOn ? "PDC +/-20ms" : "ZERO LAT");

    const int detectMode = nbundle::dsp::loadInt(apvts, NAlign::params::kDetectMode, 0);
    detectModeBtn.setButtonText(NAlign::params::kDetectModeNames[static_cast<size_t>(std::clamp(detectMode, 0, 1))]);
    detectModeBtn.setToggleState(detectMode == 0, juce::dontSendNotification);

    const int monMode = nbundle::dsp::loadInt(apvts, NAlign::params::kMonitorMode, 0);
    for (int i = 0; i < NAlign::params::kMonitorModeCount; ++i)
        monitorBtns[static_cast<size_t>(i)].setToggleState(i == monMode, juce::dontSendNotification);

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
    powerBtn.setBounds(124, 11, 24, 26);
    prevPresetBtn.setBounds(152, 11, 20, 26);
    presetDisplay.setBounds(174, 10, 152, 28);
    nextPresetBtn.setBounds(328, 11, 20, 26);
    savePresetBtn.setBounds(352, 11, 36, 26);

    slotABtn.setBounds(394, 11, 20, 26);
    copyABBtn.setBounds(415, 11, 18, 26);
    slotBBtn.setBounds(434, 11, 20, 26);
    undoBtn.setBounds(460, 11, 34, 26);
    redoBtn.setBounds(496, 11, 34, 26);

    pdcModeBtn.setBounds(536, 11, 82, 26);
    autoAlignBtn.setBounds(624, 11, 78, 26);
    autoPhaseBtn.setBounds(706, 11, 78, 26);
    autoTrackBtn.setBounds(788, 11, 66, 26);
    resetBtn.setBounds(858, 11, 44, 26);
    scaleBtn.setBounds(906, 11, 42, 26);

    // Upper Deck (y=56..268)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 850, 212);
    meterBridge.setBounds(870, 56, 78, 212);

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size = 54)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    // Card 1: Time, Polarity & Detector (x=12..474, y=278..528)
    modeBtns[0].setBounds(24, 308, 108, 24);
    modeBtns[1].setBounds(136, 308, 116, 24);
    detectModeBtn.setBounds(258, 308, 98, 24);
    invertBtn.setBounds(362, 308, 100, 24);

    placeKnob(delayMsSlider,     62,  352, 52);
    placeKnob(fineSamplesSlider, 138, 352, 52);
    placeKnob(focusHpfSlider,    214, 352, 50);
    placeKnob(focusLpfSlider,    286, 352, 50);

    // Card 2: Phase Rotation, Monitor & Output (x=486..948, y=278..528)
    monitorBtns[0].setBounds(568, 308, 86, 24);
    monitorBtns[1].setBounds(658, 308, 92, 24);
    monitorBtns[2].setBounds(754, 308, 86, 24);
    monitorBtns[3].setBounds(844, 308, 92, 24);

    placeKnob(phaseDegSlider,    530, 352, 52);
    placeKnob(phaseFreqSlider,   604, 352, 52);
    placeKnob(lowPhaseDegSlider, 678, 352, 52);
    placeKnob(lowXoverHzSlider,  752, 352, 52);
    placeKnob(mixSlider,         826, 352, 52);
    placeKnob(trimDbSlider,      900, 352, 52);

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

    drawBrandBadge(g, { 12, 4, 108, 40 }, "nAlign", "PHASE + TIME");

    // Cards
    nbundle::drawCard(g, { 12,  278, 462, 250 }, "TIME, POLARITY & DETECTOR", kGold);
    nbundle::drawCard(g, { 486, 278, 462, 250 }, "PHASE ROTATION & MONITOR",  kSky);

    // Card 1 Knob Readouts
    nbundle::drawKnobReadout(g, delayMsSlider,     "DELAY",  fmtSignedMs(delayMsSlider.getValue()));
    nbundle::drawKnobReadout(g, fineSamplesSlider, "FINE",   fmtSignedSamples(fineSamplesSlider.getValue()));
    nbundle::drawKnobReadout(g, focusHpfSlider,    "HPF",    nbundle::fmtFreq(focusHpfSlider.getValue()));
    nbundle::drawKnobReadout(g, focusLpfSlider,    "LPF",    nbundle::fmtFreq(focusLpfSlider.getValue()));

    // Card 1 Total Delay / Polarity Summary Well
    {
        const juce::Rectangle<int> sumBox(332, 348, 130, 96);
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
        g.drawText(fmtSignedMs(totalMs), sumBox.getX() + 8, sumBox.getY() + 23, sumBox.getWidth() - 16, 18, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.setColour(kSky);
        g.drawText(fmtSignedSamples(totalSmpl), sumBox.getX() + 8, sumBox.getY() + 44, sumBox.getWidth() - 16, 14, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(inv ? kCoral : kEmerald);
        g.drawText(inv ? "POL: INVERT 180" : "POL: NORMAL 0", sumBox.getX() + 8, sumBox.getY() + 68, sumBox.getWidth() - 16, 14, juce::Justification::centredLeft);
    }

    // Card 1 Bottom Status Well
    {
        const juce::Rectangle<int> infoBox(24, 472, 438, 42);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(infoBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(infoBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        const int mode = nbundle::dsp::loadInt(processor.getState(), NAlign::params::kMode, 0);
        const bool pdcOn = nbundle::dsp::loadBool(processor.getState(), NAlign::params::kPdcMode, false);
        const juce::String routeText = (mode == 0)
            ? "ROUTING: REF = LEFT CH  |  ALIGNED = RIGHT CH"
            : (pdcOn ? "EXT SC + PDC +/-20ms: NEGATIVE DELAY ADVANCES TARGET"
                     : "EXT SC (ZERO LAT): ENABLE PDC +/-20ms FOR NEGATIVE DELAY");
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(mode == 1 && !pdcOn ? kAmber : kTextMuted);
        g.drawFittedText(routeText, infoBox.reduced(10, 2), juce::Justification::centredLeft, 1, 0.85f);
    }

    // Card 2 Monitor Label
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("MONITOR", 498, 308, 66, 24, juce::Justification::centredLeft);

    // Card 2 Knob Readouts
    nbundle::drawKnobReadout(g, phaseDegSlider,    "PHASE",  juce::String(phaseDegSlider.getValue(), 1) + " deg");
    nbundle::drawKnobReadout(g, phaseFreqSlider,   "FREQ",   nbundle::fmtFreq(phaseFreqSlider.getValue()));
    nbundle::drawKnobReadout(g, lowPhaseDegSlider, "LOW PH", fmtSignedDeg(lowPhaseDegSlider.getValue()));
    nbundle::drawKnobReadout(g, lowXoverHzSlider,  "XOVER",  nbundle::fmtFreq(lowXoverHzSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,         "MIX",    nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, trimDbSlider,      "TRIM",   nbundle::fmtDb(trimDbSlider.getValue()));

    // Card 2 Bottom Status Well
    {
        const juce::Rectangle<int> apBox(498, 472, 438, 42);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(apBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(apBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        const int monMode = nbundle::dsp::loadInt(processor.getState(), NAlign::params::kMonitorMode, 0);
        const juce::String monLabel = (monMode == 0)
            ? "MONITOR: TARGET (NORMAL OUTPUT)"
            : ("AUDITIONING: " + juce::String(NAlign::params::kMonitorModeNames[static_cast<size_t>(std::clamp(monMode, 0, 3))])
               + juce::String::fromUTF8(" \xe2\x80\x94 SWITCH TO TARGET WHEN DONE"));

        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(monMode == 0 ? kSky : kAmber);
        g.drawText(monLabel, apBox.getX() + 10, apBox.getY() + 6, apBox.getWidth() - 20, 14, juce::Justification::centredLeft);

        const juce::String detail = "Full: -" + juce::String(phaseDegSlider.getValue(), 1) + " deg @ " + nbundle::fmtFreq(phaseFreqSlider.getValue())
            + "   |   Low: " + fmtSignedDeg(lowPhaseDegSlider.getValue()) + " < " + nbundle::fmtFreq(lowXoverHzSlider.getValue());
        g.setFont(juce::Font(juce::FontOptions(9.0f)));
        g.setColour(kTextMuted);
        g.drawText(detail, apBox.getX() + 10, apBox.getY() + 22, apBox.getWidth() - 20, 14, juce::Justification::centredLeft);
    }
}

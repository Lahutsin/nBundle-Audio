#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseW = 980;
constexpr int kBaseH = 620;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

juce::String fmtSignedMs(double ms)
{
    if (std::abs(ms) < 0.005)
        ms = 0.0;
    const juce::String sign = (ms > 0.005) ? "+" : "";
    return sign + juce::String(ms, 2) + " ms";
}

juce::String fmtSignedSamples(double smpl)
{
    if (std::abs(smpl) < 0.05)
        smpl = 0.0;
    const juce::String sign = (smpl > 0.02) ? "+" : "";
    return sign + juce::String(smpl, 1) + " smp";
}
} // namespace

//==============================================================================
// AlignMixOledDisplay (GROUP MATRIX + CORR/WAVEFORM)
//==============================================================================
AlignMixOledDisplay::AlignMixOledDisplay(NAlignMixAudioProcessor& proc)
    : processor(proc)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void AlignMixOledDisplay::updateData(const NAlignMix::GroupStatusSnapshot& groupSnap,
                                     const NAlignMix::TrackSolution& sol,
                                     const NAlignMix::MeterSnapshot& meters)
{
    latestGroup = groupSnap;
    latestSol = sol;
    latestMeters = meters;
    repaint();
}

juce::Rectangle<float> AlignMixOledDisplay::getTabRect(int idx) const
{
    const float w = 104.0f;
    const float startX = static_cast<float>(getWidth()) - 14.0f - 2.0f * (w + 4.0f);
    return { startX + static_cast<float>(idx) * (w + 4.0f), 34.0f, w, 18.0f };
}

juce::Rectangle<float> AlignMixOledDisplay::getMatrixRefBtnRect(int rowIdx) const
{
    const float y = 62.0f + static_cast<float>(rowIdx) * 28.0f;
    return { 18.0f, y + 4.0f, 44.0f, 20.0f };
}

void AlignMixOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto pt = e.position;
    for (int i = 0; i < 2; ++i)
    {
        if (getTabRect(i).contains(pt))
        {
            viewMode = static_cast<ViewMode>(i);
            repaint();
            return;
        }
    }

    if (viewMode == ViewMode::GroupMatrix)
    {
        const int maxRows = std::min(6, static_cast<int>(latestGroup.members.size()));
        for (int i = 0; i < maxRows; ++i)
        {
            if (getMatrixRefBtnRect(i).contains(pt))
            {
                processor.setGroupReference(latestGroup.members[static_cast<size_t>(i)].trackId);
                repaint();
                return;
            }
        }
    }
}

void AlignMixOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();

    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(b, 7.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(b.reduced(0.5f), 7.0f, 1.0f);

    // Top status strip
    {
        const juce::String grpName = NAlignMix::params::kGroupNames[static_cast<size_t>(std::clamp(latestGroup.groupIndex, 0, 7))];
        juce::Colour stCol = kGold;
        if (latestGroup.state == NAlignMix::GroupAlignState::Aligned)
            stCol = kEmerald;
        else if (latestGroup.state == NAlignMix::GroupAlignState::ArmedWaitingForAudio)
            stCol = kAmber;
        else if (latestGroup.state == NAlignMix::GroupAlignState::Analyzing)
            stCol = kSky;

        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(stCol);
        g.drawText(grpName + "  (" + juce::String(latestGroup.memberCount) + " TRACKS)  |  " + latestGroup.statusMessage,
                   14, 7, 570, 18, juce::Justification::centredLeft, true);

        const double pdcMs = (static_cast<double>(latestMeters.pdcSamples) / std::max(8000.0, latestMeters.sampleRate)) * 1000.0;
        const juce::String pdcStr = (latestMeters.pdcSamples > 0)
            ? ("GROUP PDC: " + juce::String(pdcMs, 1) + " ms (" + juce::String(latestMeters.pdcSamples) + " smp)")
            : "ZERO LATENCY MODE (0 smp)";
        g.setColour(kTextMuted);
        g.drawText(pdcStr, 590, 7, getWidth() - 604, 18, juce::Justification::centredRight);

        g.setColour(kCardBorder.withAlpha(0.75f));
        g.drawHorizontalLine(29, 10.0f, b.getWidth() - 10.0f);
    }

    // View tabs
    const std::array<const char*, 2> tabNames { "GROUP MATRIX", "CORR + WAVE" };
    for (int i = 0; i < 2; ++i)
    {
        const auto tr = getTabRect(i);
        const bool active = (static_cast<int>(viewMode) == i);
        g.setColour(active ? kGold.withAlpha(0.22f) : kCtrlBg);
        g.fillRoundedRectangle(tr, 3.5f);
        g.setColour(active ? kGold : kCardBorder);
        g.drawRoundedRectangle(tr, 3.5f, 1.0f);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(active ? kGoldBright : kTextMuted);
        g.drawText(tabNames[static_cast<size_t>(i)], tr, juce::Justification::centred);
    }

    if (viewMode == ViewMode::GroupMatrix)
    {
        // Column headers
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextDim);
        g.drawText("ROLE", 18, 36, 44, 14, juce::Justification::centred);
        g.drawText("TRACK", 70, 36, 150, 14, juce::Justification::centredLeft);
        g.drawText("TIME OFFSET (-25 .. 0 .. +25 ms)", 228, 36, 260, 14, juce::Justification::centred);
        g.drawText("DELAY", 496, 36, 72, 14, juce::Justification::centredRight);
        g.drawText("POL / PH", 574, 36, 86, 14, juce::Justification::centred);

        const int maxRows = std::min(6, static_cast<int>(latestGroup.members.size()));
        for (int i = 0; i < maxRows; ++i)
        {
            const auto& m = latestGroup.members[static_cast<size_t>(i)];
            const float y = 62.0f + static_cast<float>(i) * 28.0f;
            const juce::Rectangle<float> rowRect(12.0f, y, b.getWidth() - 24.0f, 25.0f);

            g.setColour(m.isSelf ? kCardTop.brighter(0.06f) : kBgObsidian.withAlpha(0.75f));
            g.fillRoundedRectangle(rowRect, 4.0f);
            g.setColour(m.isSelf ? kGold.withAlpha(0.65f) : kCardBorder.withAlpha(0.75f));
            g.drawRoundedRectangle(rowRect, 4.0f, m.isSelf ? 1.1f : 0.8f);

            // Role pill (click to set as REF)
            const auto refBtn = getMatrixRefBtnRect(i);
            g.setColour(m.isReference ? kGold.withAlpha(0.28f) : kCtrlBg);
            g.fillRoundedRectangle(refBtn, 3.0f);
            g.setColour(m.isReference ? kGold : kCardBorder);
            g.drawRoundedRectangle(refBtn, 3.0f, 0.9f);
            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.setColour(m.isReference ? kGoldBright : kTextMuted);
            g.drawText(m.isReference ? "REF" : ("T" + juce::String(i + 1)), refBtn, juce::Justification::centred);

            // Track name + level dot
            const bool hasSig = m.levelDb > -48.0f;
            g.setColour(hasSig ? kEmerald : kTextDim.withAlpha(0.45f));
            g.fillEllipse(70.0f, y + 9.5f, 6.0f, 6.0f);

            g.setFont(juce::Font(juce::FontOptions(10.5f, m.isSelf ? juce::Font::bold : juce::Font::plain)));
            g.setColour(m.bypassed ? kTextDim : (m.isSelf ? kGoldBright : kTextMain));
            const juce::String nm = m.isSelf ? (m.name + " *") : m.name;
            g.drawFittedText(nm, juce::Rectangle<int>(82, static_cast<int>(y), 140, 25), juce::Justification::centredLeft, 1, 0.85f);

            // Bipolar time-offset bar (-25..+25 ms)
            const juce::Rectangle<float> barTrack(228.0f, y + 6.0f, 260.0f, 13.0f);
            g.setColour(kSurfaceWell);
            g.fillRoundedRectangle(barTrack, 3.0f);
            g.setColour(kCardBorder);
            g.drawRoundedRectangle(barTrack, 3.0f, 0.8f);

            const float cx = barTrack.getCentreX();
            g.setColour(kBorderLight);
            g.drawVerticalLine(static_cast<int>(cx), barTrack.getY() + 1.0f, barTrack.getBottom() - 1.0f);

            const float normOff = std::clamp(m.appliedDelayMs / 25.0f, -1.0f, 1.0f);
            if (std::abs(normOff) > 0.004f)
            {
                const float x1 = cx;
                const float x2 = cx + normOff * (barTrack.getWidth() * 0.48f);
                g.setColour(normOff < 0.0f ? kCyan : kGold);
                g.fillRoundedRectangle(std::min(x1, x2), barTrack.getY() + 2.0f, std::max(2.0f, std::abs(x2 - x1)), barTrack.getHeight() - 4.0f, 2.0f);
            }

            // Delay readout
            g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
            g.setColour(m.isReference ? kGold : kTextMain);
            g.drawText(fmtSignedMs(m.appliedDelayMs), 494, static_cast<int>(y), 74, 25, juce::Justification::centredRight);

            // Polarity + Phase readout
            const auto degSym = juce::String::fromUTF8("\xc2\xb0");
            juce::String polStr = m.appliedInvert ? ("180" + degSym) : ("0" + degSym);
            if (m.appliedPhaseDeg > 1.0f && m.appliedPhaseDeg < 359.0f)
                polStr += " / " + juce::String(static_cast<int>(std::round(m.appliedPhaseDeg))) + degSym;
            g.setColour(m.appliedInvert ? kCoral : kTextMuted);
            g.drawText(polStr, 574, static_cast<int>(y), 86, 25, juce::Justification::centred);

            // Correlation Before -> After
            if (m.isReference)
            {
                g.setColour(kGold);
                g.drawText("MASTER REFERENCE", 666, static_cast<int>(y), getWidth() - 684, 25, juce::Justification::centredRight);
            }
            else if (m.aligned)
            {
                const juce::String corrStr = "CORR " + juce::String(m.corrBefore, 2) + " -> " + juce::String(m.corrAfter, 2)
                                           + "  (" + juce::String(static_cast<int>(std::round(m.confidence * 100.0f))) + "%)";
                g.setColour(m.corrAfter >= m.corrBefore + 0.05f ? kEmerald : kSky);
                g.drawText(corrStr, 666, static_cast<int>(y), getWidth() - 684, 25, juce::Justification::centredRight);
            }
            else
            {
                g.setColour(kTextDim);
                g.drawText("UNALIGNED", 666, static_cast<int>(y), getWidth() - 684, 25, juce::Justification::centredRight);
            }
        }

        if (static_cast<int>(latestGroup.members.size()) > 6)
        {
            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            g.setColour(kTextMuted);
            g.drawText("+ " + juce::String(static_cast<int>(latestGroup.members.size()) - 6) + " more tracks active in this group",
                       16, static_cast<int>(b.getBottom()) - 20, 400, 14, juce::Justification::centredLeft);
        }
        else if (latestGroup.memberCount < 2)
        {
            g.setFont(juce::Font(juce::FontOptions(10.0f)));
            g.setColour(kTextDim);
            g.drawText("Insert nAlignMix on 2 or more live drum / multi-mic tracks in the same Group (A-H), then click ALIGN GROUP.",
                       16, 150, getWidth() - 32, 24, juce::Justification::centred);
        }
    }
    else
    {
        // CORR + WAVEFORM View
        const juce::Rectangle<float> corrPlot(14.0f, 60.0f, 440.0f, b.getHeight() - 76.0f);
        const juce::Rectangle<float> wavePlot(464.0f, 60.0f, b.getWidth() - 478.0f, b.getHeight() - 76.0f);

        // 1) GCC-PHAT Correlation Plot (-25..+25 ms)
        {
            g.setColour(kBgObsidian.withAlpha(0.75f));
            g.fillRoundedRectangle(corrPlot, 5.0f);
            g.setColour(kCardBorder);
            g.drawRoundedRectangle(corrPlot, 5.0f, 1.0f);

            const auto inner = corrPlot.reduced(10.0f, 20.0f);
            const float midY = inner.getCentreY();
            const float midX = inner.getCentreX();

            g.setColour(kCardBorder.withAlpha(0.6f));
            g.drawHorizontalLine(static_cast<int>(midY), inner.getX(), inner.getRight());
            g.drawVerticalLine(static_cast<int>(midX), inner.getY(), inner.getBottom());

            juce::Path p;
            for (int i = 0; i < NAlignMix::kCorrCurvePoints; ++i)
            {
                const float nx = static_cast<float>(i) / static_cast<float>(NAlignMix::kCorrCurvePoints - 1);
                const float px = inner.getX() + nx * inner.getWidth();
                const float v = std::clamp(latestSol.corrCurve[static_cast<size_t>(i)], -1.0f, 1.0f);
                const float py = midY - v * (inner.getHeight() * 0.45f);
                if (i == 0) p.startNewSubPath(px, py);
                else        p.lineTo(px, py);
            }
            g.setColour(kSky);
            g.strokePath(p, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const float curDelayMs = nbundle::dsp::loadFloat(processor.getState(), NAlignMix::params::kDelayMs, 0.0f);
            const float cx = inner.getX() + std::clamp((curDelayMs + 25.0f) / 50.0f, 0.0f, 1.0f) * inner.getWidth();
            g.setColour(kGold);
            g.drawLine(cx, inner.getY(), cx, inner.getBottom(), 1.6f);

            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            g.setColour(kTextMuted);
            g.drawText("WEIGHTED GCC-PHAT (-25 .. +25 ms)", corrPlot.getX() + 10.0f, corrPlot.getY() + 3.0f, 260.0f, 14.0f, juce::Justification::centredLeft);
        }

        // 2) Aligned Transient Waveform Overlay (REF vs TARGET)
        {
            g.setColour(kBgObsidian.withAlpha(0.75f));
            g.fillRoundedRectangle(wavePlot, 5.0f);
            g.setColour(kCardBorder);
            g.drawRoundedRectangle(wavePlot, 5.0f, 1.0f);

            const auto inner = wavePlot.reduced(10.0f, 20.0f);
            const float midY = inner.getCentreY();
            g.setColour(kCardBorder.withAlpha(0.6f));
            g.drawHorizontalLine(static_cast<int>(midY), inner.getX(), inner.getRight());

            float pk = 0.02f;
            for (int i = 0; i < NAlignMix::kWaveSnapshotSize; ++i)
            {
                pk = std::max(pk, std::abs(latestSol.refWave[static_cast<size_t>(i)]));
                pk = std::max(pk, std::abs(latestSol.tgtWave[static_cast<size_t>(i)]));
            }
            const float gain = 0.45f * inner.getHeight() / pk;

            juce::Path refP, tgtP;
            for (int i = 0; i < NAlignMix::kWaveSnapshotSize; ++i)
            {
                const float nx = static_cast<float>(i) / static_cast<float>(NAlignMix::kWaveSnapshotSize - 1);
                const float px = inner.getX() + nx * inner.getWidth();
                const float pyR = midY - latestSol.refWave[static_cast<size_t>(i)] * gain;
                const float pyT = midY - latestSol.tgtWave[static_cast<size_t>(i)] * gain;
                if (i == 0) { refP.startNewSubPath(px, pyR); tgtP.startNewSubPath(px, pyT); }
                else        { refP.lineTo(px, pyR);          tgtP.lineTo(px, pyT); }
            }
            g.setColour(kCyan.withAlpha(0.88f));
            g.strokePath(refP, juce::PathStrokeType(1.6f));
            g.setColour(kGold.withAlpha(0.92f));
            g.strokePath(tgtP, juce::PathStrokeType(1.6f));

            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            g.setColour(kTextMuted);
            g.drawText("ALIGNED TRANSIENT OVERLAY (CYAN=REF  GOLD=TRACK)",
                       wavePlot.getX() + 10.0f, wavePlot.getY() + 3.0f, wavePlot.getWidth() - 20.0f, 14.0f, juce::Justification::centredLeft);
        }
    }
}

//==============================================================================
// NAlignMixAudioProcessorEditor
//==============================================================================
NAlignMixAudioProcessorEditor::NAlignMixAudioProcessorEditor(NAlignMixAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NAlignMix::params::kPower, powerBtn);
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
        if (presetBrowser) presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("accent", "eab354");
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    addAndMakeVisible(slotABtn);

    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); refreshControlStates(); };
    addAndMakeVisible(copyABBtn);

    slotBBtn.getProperties().set("accent", "4ea8e8");
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);

    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(redoBtn);

    alignGroupBtn.getProperties().set("accent", "eab354");
    alignGroupBtn.getProperties().set("solidOn", true);
    alignGroupBtn.setToggleState(true, juce::dontSendNotification);
    alignGroupBtn.onClick = [this]
    {
        processor.triggerAlignGroup();
        refreshControlStates();
    };
    addAndMakeVisible(alignGroupBtn);

    setRefBtn.getProperties().set("accent", "4ea8e8");
    setRefBtn.onClick = [this]
    {
        processor.makeThisTrackReference();
        refreshControlStates();
    };
    addAndMakeVisible(setRefBtn);

    resetGrpBtn.onClick = [this]
    {
        processor.resetGroup();
        refreshControlStates();
    };
    addAndMakeVisible(resetGrpBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<AlignMixOledDisplay>(processor);
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: Group Routing & Auto Solver
    const std::array<const char*, 8> grpShort { "A", "B", "C", "D", "E", "F", "G", "H" };
    for (int i = 0; i < NAlignMix::params::kGroupCount; ++i)
    {
        auto& b = groupBtns[static_cast<size_t>(i)];
        b.setButtonText(grpShort[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NAlignMix::params::kGroup, static_cast<float>(i));
            processor.syncGroupMembership();
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    trackNameEditor.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    trackNameEditor.setColour(juce::TextEditor::backgroundColourId, nbundle::theme::kSurfaceWell);
    trackNameEditor.setColour(juce::TextEditor::outlineColourId, nbundle::theme::kCardBorder);
    trackNameEditor.setColour(juce::TextEditor::focusedOutlineColourId, nbundle::theme::kGold);
    trackNameEditor.setColour(juce::TextEditor::textColourId, nbundle::theme::kTextMain);
    trackNameEditor.setText(processor.getTrackName(), false);
    trackNameEditor.addListener(this);
    addAndMakeVisible(trackNameEditor);

    pdcModeBtn.getProperties().set("accent", "42c288");
    pdcModeAtt = std::make_unique<ButtonAttachment>(apvts, NAlignMix::params::kPdcMode, pdcModeBtn);
    addAndMakeVisible(pdcModeBtn);

    for (int i = 0; i < NAlignMix::params::kAlignModeCount; ++i)
    {
        auto& b = alignModeBtns[static_cast<size_t>(i)];
        b.setButtonText(NAlignMix::params::kAlignModeNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", i == 2 ? "42c288" : "4ea8e8");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NAlignMix::params::kAlignMode, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    auto initKnob = [this](juce::Slider& s, const juce::String& accentHex, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accentHex, bipolar, defVal);
        s.onValueChange = [this] { repaint(); };
        addAndMakeVisible(s);
    };

    initKnob(focusHpfSlider,    "e87b4a",   40.0);
    initKnob(focusLpfSlider,    "4ea8e8", 8000.0);
    initKnob(spectralAmtSlider, "42c288",   75.0);

    // Card 2: Track Alignment & Fine Trim
    invertBtn.getProperties().set("accent", "e87b4a");
    invertAtt = std::make_unique<ButtonAttachment>(apvts, NAlignMix::params::kInvert, invertBtn);
    addAndMakeVisible(invertBtn);

    initKnob(delayMsSlider,     "eab354",   0.0, true);
    initKnob(fineSamplesSlider, "4ea8e8",   0.0, true);
    initKnob(phaseDegSlider,    "42c288",   0.0);
    initKnob(phaseFreqSlider,   "4ea8e8", 220.0);
    initKnob(mixSlider,         "eab354", 100.0);
    initKnob(trimDbSlider,      "4ea8e8",   0.0, true);

    focusHpfAtt    = std::make_unique<SliderAttachment>(apvts, NAlignMix::params::kFocusHpf,    focusHpfSlider);
    focusLpfAtt    = std::make_unique<SliderAttachment>(apvts, NAlignMix::params::kFocusLpf,    focusLpfSlider);
    spectralAmtAtt = std::make_unique<SliderAttachment>(apvts, NAlignMix::params::kSpectralAmt, spectralAmtSlider);
    delayMsAtt     = std::make_unique<SliderAttachment>(apvts, NAlignMix::params::kDelayMs,     delayMsSlider);
    fineSamplesAtt = std::make_unique<SliderAttachment>(apvts, NAlignMix::params::kFineSamples, fineSamplesSlider);
    phaseDegAtt    = std::make_unique<SliderAttachment>(apvts, NAlignMix::params::kPhaseDeg,    phaseDegSlider);
    phaseFreqAtt   = std::make_unique<SliderAttachment>(apvts, NAlignMix::params::kPhaseFreq,   phaseFreqSlider);
    mixAtt         = std::make_unique<SliderAttachment>(apvts, NAlignMix::params::kMix,         mixSlider);
    trimDbAtt      = std::make_unique<SliderAttachment>(apvts, NAlignMix::params::kTrimDb,      trimDbSlider);

    // Preset Browser
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nAlignMix";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& pr = NAlignMix::presets::kFactoryPresets[static_cast<size_t>(i)];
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
    adapter.onPresetChanged = [this] { updatePresetDisplay(); refreshControlStates(); };
    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    addChildComponent(*presetBrowser);

    const float savedScale = nbundle::loadSavedUiScale("nAlignMix", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseW, kBaseH);
    applyUiScale(scaleIndex, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NAlignMixAudioProcessorEditor::~NAlignMixAudioProcessorEditor()
{
    stopTimer();
    trackNameEditor.removeListener(this);
    setLookAndFeel(nullptr);
}

void NAlignMixAudioProcessorEditor::commitTrackName()
{
    const auto txt = trackNameEditor.getText().trim();
    if (txt.isNotEmpty())
        processor.setTrackName(txt, true);
}

void NAlignMixAudioProcessorEditor::textEditorReturnKeyPressed(juce::TextEditor&)
{
    commitTrackName();
    unfocusAllComponents();
}

void NAlignMixAudioProcessorEditor::textEditorFocusLost(juce::TextEditor&)
{
    commitTrackName();
}

juce::File NAlignMixAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nAlignMix")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NAlignMixAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    if (persist)
        nbundle::saveUiScale("nAlignMix", s);
}

void NAlignMixAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nAlignMix Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NAlignMixAudioProcessorEditor> safeThis(this);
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

void NAlignMixAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NAlignMixAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const int grp = processor.getCurrentGroupIndex();
    for (int i = 0; i < NAlignMix::params::kGroupCount; ++i)
        groupBtns[static_cast<size_t>(i)].setToggleState(i == grp, juce::dontSendNotification);

    const int mode = nbundle::dsp::loadInt(apvts, NAlignMix::params::kAlignMode, 1);
    for (int i = 0; i < NAlignMix::params::kAlignModeCount; ++i)
        alignModeBtns[static_cast<size_t>(i)].setToggleState(i == mode, juce::dontSendNotification);

    const bool pdcOn = nbundle::dsp::loadBool(apvts, NAlignMix::params::kPdcMode, true);
    pdcModeBtn.setButtonText(pdcOn ? "PDC +/-25ms" : "ZERO LAT");

    spectralAmtSlider.setEnabled(mode == 2);
    phaseDegSlider.setEnabled(mode == 1);
    phaseFreqSlider.setEnabled(mode == 1);

    if (currentGroup.state == NAlignMix::GroupAlignState::ArmedWaitingForAudio)
        alignGroupBtn.setButtonText("ARMED...");
    else if (currentGroup.state == NAlignMix::GroupAlignState::Analyzing)
        alignGroupBtn.setButtonText("ALIGNING...");
    else
        alignGroupBtn.setButtonText("ALIGN GROUP");

    if (!trackNameEditor.hasKeyboardFocus(true))
    {
        const auto curName = processor.getTrackName();
        if (trackNameEditor.getText() != curName)
            trackNameEditor.setText(curName, false);
    }

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());
}

void NAlignMixAudioProcessorEditor::timerCallback()
{
    processor.syncGroupMembership();
    currentMeters = processor.getDsp().getMeterSnapshot();
    currentGroup  = processor.getGroupStatus();
    currentSol    = processor.getLatestSolutionSnapshot();

    if (oledDisplay)
        oledDisplay->updateData(currentGroup, currentSol, currentMeters);

    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          0.0f, false);
    refreshControlStates();
    repaint();
}

void NAlignMixAudioProcessorEditor::resized()
{
    // Header Bar (y=0..48)
    powerBtn.setBounds(136, 11, 24, 26);
    prevPresetBtn.setBounds(164, 11, 20, 26);
    presetDisplay.setBounds(186, 10, 214, 28);
    nextPresetBtn.setBounds(402, 11, 20, 26);
    savePresetBtn.setBounds(426, 11, 36, 26);

    slotABtn.setBounds(468, 11, 20, 26);
    copyABBtn.setBounds(489, 11, 18, 26);
    slotBBtn.setBounds(508, 11, 20, 26);
    undoBtn.setBounds(534, 11, 36, 26);
    redoBtn.setBounds(572, 11, 36, 26);

    // Flush-right header group (kBaseW = 980, right margin = 12 -> right edge = 968)
    alignGroupBtn.setBounds(674, 11, 112, 26);
    setRefBtn.setBounds(790, 11, 68, 26);
    resetGrpBtn.setBounds(862, 11, 56, 26);
    scaleBtn.setBounds(922, 11, 46, 26);

    // Upper Deck (y=56..316, height=260)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 870, 260);
    meterBridge.setBounds(890, 56, 78, 260);

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size = 56)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    // Card 1: Group Routing & Auto Solver (x=12..486, y=326..608)
    for (int i = 0; i < 8; ++i)
        groupBtns[static_cast<size_t>(i)].setBounds(24 + i * 32, 356, 29, 24);
    pdcModeBtn.setBounds(370, 356, 104, 24);

    trackNameEditor.setBounds(24, 388, 166, 24);
    for (int i = 0; i < 3; ++i)
        alignModeBtns[static_cast<size_t>(i)].setBounds(198 + i * 93, 388, 89, 24);

    placeKnob(focusHpfSlider,     80, 448, 54);
    placeKnob(focusLpfSlider,    162, 448, 54);
    placeKnob(spectralAmtSlider, 244, 448, 54);

    // Card 2: Track Alignment & Fine Trim (x=496..968, y=326..608)
    invertBtn.setBounds(508, 356, 106, 24);

    placeKnob(delayMsSlider,     542, 412, 54);
    placeKnob(fineSamplesSlider, 618, 412, 54);
    placeKnob(phaseDegSlider,    694, 412, 54);
    placeKnob(phaseFreqSlider,   770, 412, 54);
    placeKnob(mixSlider,         846, 412, 54);
    placeKnob(trimDbSlider,      922, 412, 54);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NAlignMixAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 12, 4, 120, 40 }, "nAlignMix", "GROUP ALIGN");

    // Cards
    nbundle::drawCard(g, { 12,  326, 474, 282 }, "GROUP ROUTING & AUTO ENGINE", kGold);
    nbundle::drawCard(g, { 496, 326, 472, 282 }, "TRACK ALIGNMENT & FINE TRIM", kSky);

    // Card 1 Knob Readouts
    nbundle::drawKnobReadout(g, focusHpfSlider,    "DET HPF",  nbundle::fmtFreq(focusHpfSlider.getValue()));
    nbundle::drawKnobReadout(g, focusLpfSlider,    "DET LPF",  nbundle::fmtFreq(focusLpfSlider.getValue()));
    nbundle::drawKnobReadout(g, spectralAmtSlider, "SPECTRAL", nbundle::fmtPct(spectralAmtSlider.getValue()));

    // Card 1 Group Summary Well
    {
        const juce::Rectangle<int> box(296, 434, 178, 86);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(box.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(box.toFloat().reduced(0.5f), 5.0f, 1.0f);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawText("ACTIVE GROUP", box.getX() + 10, box.getY() + 8, box.getWidth() - 20, 12, juce::Justification::centredLeft);

        const juce::String grpStr = juce::String(NAlignMix::params::kGroupNames[static_cast<size_t>(std::clamp(currentGroup.groupIndex, 0, 7))])
            + " (" + juce::String(currentGroup.memberCount) + " TRK)";
        g.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
        g.setColour(kGold);
        g.drawText(grpStr, box.getX() + 10, box.getY() + 23, box.getWidth() - 20, 18, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(9.5f)));
        g.setColour(kEmerald);
        const juce::String confStr = currentSol.serial > 0
            ? ("CONF: " + juce::String(static_cast<int>(std::round(currentSol.confidence * 100.0f))) + "%   CORR: " + juce::String(currentSol.corrAfter, 2))
            : "CLICK ALIGN GROUP TO SYNC";
        g.drawText(confStr, box.getX() + 10, box.getY() + 46, box.getWidth() - 20, 14, juce::Justification::centredLeft);

        g.setColour(kTextMuted);
        const int mode = nbundle::dsp::loadInt(processor.getState(), NAlignMix::params::kAlignMode, 1);
        g.drawText("MODE: " + juce::String(NAlignMix::params::kAlignModeNames[static_cast<size_t>(std::clamp(mode, 0, 2))]),
                   box.getX() + 10, box.getY() + 64, box.getWidth() - 20, 14, juce::Justification::centredLeft);
    }

    // Card 1 Bottom Hint
    {
        const juce::Rectangle<int> infoBox(24, 540, 450, 56);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(infoBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(infoBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.setColour(kGold);
        g.drawText("MULTI-TRACK LIVE DRUMS & MIC WORKFLOW", infoBox.getX() + 10, infoBox.getY() + 8, infoBox.getWidth() - 20, 14, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(9.0f)));
        g.setColour(kTextMuted);
        g.drawFittedText("1. Place nAlignMix on all live mics in the same Group (A-H).  2. Pick a REF track (e.g. Overheads).\n3. Press Play & click ALIGN GROUP once - all tracks auto-align time, polarity, and phase together.",
                         infoBox.reduced(10, 22).translated(0, 6), juce::Justification::topLeft, 2);
    }

    // Card 2 Top Readout (Total Offset & Polarity)
    {
        const double sr = std::max(8000.0, currentMeters.sampleRate);
        const double totalMs = delayMsSlider.getValue() + (fineSamplesSlider.getValue() / sr) * 1000.0;
        const double totalSmpl = delayMsSlider.getValue() * (sr * 0.001) + fineSamplesSlider.getValue();
        const auto degSym = juce::String::fromUTF8("\xc2\xb0");
        const juce::String topInfo = "TOTAL: " + fmtSignedMs(totalMs) + " (" + fmtSignedSamples(totalSmpl) + ")   |   POL: "
            + (invertBtn.getToggleState() ? ("180" + degSym + " INV") : ("0" + degSym + " NORM"));
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(kGold);
        g.drawText(topInfo, 622, 356, 334, 24, juce::Justification::centredRight);
    }

    // Card 2 Knob Readouts
    nbundle::drawKnobReadout(g, delayMsSlider,     "DELAY",  fmtSignedMs(delayMsSlider.getValue()));
    nbundle::drawKnobReadout(g, fineSamplesSlider, "FINE",   fmtSignedSamples(fineSamplesSlider.getValue()));
    nbundle::drawKnobReadout(g, phaseDegSlider,    "PHASE",  juce::String(phaseDegSlider.getValue(), 0) + juce::String::fromUTF8("\xc2\xb0"));
    nbundle::drawKnobReadout(g, phaseFreqSlider,   "FREQ",   nbundle::fmtFreq(phaseFreqSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,         "MIX",    nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, trimDbSlider,      "TRIM",   nbundle::fmtDb(trimDbSlider.getValue()));

    // Card 2 Bottom Telemetry Well
    {
        const juce::Rectangle<int> stBox(508, 520, 448, 76);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(stBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(stBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        const bool pdcOn = nbundle::dsp::loadBool(processor.getState(), NAlignMix::params::kPdcMode, true);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(pdcOn ? kEmerald : kAmber);
        g.drawText(pdcOn ? "UNIFORM GROUP PDC (+/-25 ms): NEGATIVE DELAY ADVANCES ROOM/OH MICS"
                         : "ZERO-LATENCY MODE: GROUP AUTO-SHIFTS TO LATEST MIC (0 ms PDC)",
                   stBox.getX() + 10, stBox.getY() + 10, stBox.getWidth() - 20, 15, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(9.5f)));
        g.setColour(kTextMain);
        const juce::String corrLine = currentSol.serial > 0
            ? ("CORRELATION: " + juce::String(currentSol.corrBefore, 2) + " -> " + juce::String(currentSol.corrAfter, 2)
               + "   |   CONFIDENCE: " + juce::String(static_cast<int>(std::round(currentSol.confidence * 100.0f))) + "%")
            : "NO GROUP ALIGNMENT RUN YET - READY TO ANALYZE LIVE AUDIO";
        g.drawText(corrLine, stBox.getX() + 10, stBox.getY() + 31, stBox.getWidth() - 20, 15, juce::Justification::centredLeft);

        g.setColour(kTextMuted);
        g.drawText(currentMeters.spectralActive
                       ? "SPECTRAL 512-TAP UNITY-MAGNITUDE ALL-PASS FIR ACTIVE (ZERO EQ COLOR)"
                       : "SUB-SAMPLE CATMULL-ROM DELAY + 2ND-ORDER ALL-PASS PHASE ENGINE",
                   stBox.getX() + 10, stBox.getY() + 51, stBox.getWidth() - 20, 15, juce::Justification::centredLeft);
    }
}

#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int kBaseW = 1140;
constexpr int kBaseH = 600;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };

juce::String fmtSt(double st)
{
    const juce::String prefix = (st > 0.05) ? "+" : "";
    return prefix + juce::String(st, 1) + " st";
}

juce::String fmtCents(double ct)
{
    const int r = static_cast<int>(std::lround(ct));
    const juce::String prefix = (r > 0) ? "+" : "";
    return prefix + juce::String(r) + " ct";
}

juce::String fmtTolCents(double ct)
{
    const int r = static_cast<int>(std::lround(ct));
    return juce::String(r) + " ct";
}
} // namespace

//==============================================================================
// TuneOledDisplay
//==============================================================================
TuneOledDisplay::TuneOledDisplay(NTuneAudioProcessor& proc)
    : processor(proc)
{
}

void TuneOledDisplay::updateData(const NTune::MeterSnapshot& meters)
{
    latestMeters = meters;
    pitchHistory = processor.getDsp().getPitchHistory();
    targetHistory = processor.getDsp().getTargetHistory();
    repaint();
}

void TuneOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();

    // Recessed OLED bezel
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(b, 8.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(b.reduced(0.5f), 8.0f, 1.0f);

    auto& apvts = processor.getState();
    const int key = nbundle::dsp::loadInt(apvts, NTune::params::kKey, 0);
    const int scale = nbundle::dsp::loadInt(apvts, NTune::params::kScale, 1);
    const int customMask = nbundle::dsp::loadInt(apvts, NTune::params::kScaleMask, 4095);
    const uint16_t activeMask = NTune::Processor::getActiveNoteMask(key, scale, customMask);

    // Top status strip inside OLED (y = 8..34)
    auto drawPill = [&](int x, int y, int w, int h, const juce::String& text, juce::Colour col)
    {
        const juce::Rectangle<float> r(static_cast<float>(x), static_cast<float>(y),
                                       static_cast<float>(w), static_cast<float>(h));
        g.setColour(col.withAlpha(0.14f));
        g.fillRoundedRectangle(r, 4.0f);
        g.setColour(col.withAlpha(0.55f));
        g.drawRoundedRectangle(r, 4.0f, 1.0f);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(col.brighter(0.2f));
        g.drawText(text, r, juce::Justification::centred);
    };

    const juce::String keyStr = (scale == NTune::params::kScaleCustom)
        ? "KEY: CUSTOM"
        : ("KEY: " + juce::String(NTune::params::kKeyNames[static_cast<size_t>(std::clamp(key, 0, 11))]));
    const juce::String scaleStr = "SCALE: " + juce::String(NTune::params::kScaleNames[static_cast<size_t>(std::clamp(scale, 0, NTune::params::kScaleCount - 1))]).toUpperCase();
    drawPill(12, 8, 84, 22, keyStr, kGold);
    drawPill(102, 8, 146, 22, scaleStr, scale == NTune::params::kScaleBypass ? kTextMuted : kSky);

    const int confPct = static_cast<int>(std::lround(latestMeters.confidence * 100.0f));
    const juce::String confStr = latestMeters.voiced ? ("TRACK: " + juce::String(confPct) + "%") : "TRACK: --";
    drawPill(254, 8, 92, 22, confStr, latestMeters.voiced ? kEmerald : kTextDim);

    drawPill(352, 8, 84, 22, "UNVOICED", latestMeters.unvoiced ? kAmber : kTextDim);

    if (latestMeters.midiActive && latestMeters.midiNote >= 0)
    {
        drawPill(442, 8, 96, 22, "MIDI: " + NTune::Processor::midiToNoteName(latestMeters.midiNote), juce::Colour(0xffc78cff));
    }
    else
    {
        const double latMs = (static_cast<double>(latestMeters.latencySamples) * 1000.0)
                           / std::max(8000.0, processor.getActiveSampleRate());
        const juce::String latStr = (latestMeters.liveMode ? "LIVE " : "STUDIO ")
                                  + juce::String(latMs, 1) + " ms";
        drawPill(442, 8, 114, 22, latStr, latestMeters.liveMode ? kEmerald : kTextMuted);
    }

    // Right side of top strip: Note readout + Cents error meter
    const juce::String noteStr = latestMeters.voiced
        ? NTune::Processor::midiToNoteName(static_cast<int>(std::lround(latestMeters.targetMidi)))
        : "--";
    const juce::String hzStr = latestMeters.voiced
        ? juce::String(latestMeters.detectedHz, 1) + " Hz"
        : "0.0 Hz";

    g.setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
    g.setColour(latestMeters.voiced ? kGoldBright : kTextDim);
    g.drawText(noteStr, 620, 7, 48, 24, juce::Justification::centredRight);

    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.setColour(kTextMuted);
    g.drawText(hzStr, 674, 8, 76, 22, juce::Justification::centredLeft);

    // Bipolar Cents Meter (-50..+50 ct)
    {
        const juce::Rectangle<float> cm(758.0f, 11.0f, 190.0f, 16.0f);
        g.setColour(kCardBg);
        g.fillRoundedRectangle(cm, 4.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(cm, 4.0f, 1.0f);

        const float midX = cm.getCentreX();
        g.setColour(kTextDim);
        g.drawVerticalLine(juce::roundToInt(midX), cm.getY() + 2.0f, cm.getBottom() - 2.0f);

        if (latestMeters.voiced)
        {
            const float norm = std::clamp(latestMeters.centsError / 50.0f, -1.0f, 1.0f);
            const float barW = std::abs(norm) * (cm.getWidth() * 0.46f);
            const float barX = (norm >= 0.0f) ? midX : (midX - barW);
            const juce::Colour col = (std::abs(latestMeters.centsError) < 12.0f) ? kEmerald
                                   : (std::abs(latestMeters.centsError) < 28.0f ? kGold : kAmber);
            g.setColour(col);
            g.fillRoundedRectangle(barX, cm.getY() + 3.0f, std::max(3.0f, barW), cm.getHeight() - 6.0f, 2.0f);
        }

        const juce::String ctTxt = latestMeters.voiced ? fmtCents(latestMeters.centsError) : "0 ct";
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        g.setColour(latestMeters.voiced ? kTextMain : kTextDim);
        g.drawText(ctTxt, 954, 8, 64, 22, juce::Justification::centredRight);
    }

    // Main Pitch Track Plot Area
    const auto plot = getPlotRect();
    g.setColour(juce::Colour(0xff080a0d));
    g.fillRoundedRectangle(plot, 5.0f);
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawRoundedRectangle(plot, 5.0f, 1.0f);

    float minMidi = 57.0f;
    float maxMidi = 71.0f;
    getMidiRange(minMidi, maxMidi);

    auto midiToY = [&](float m) -> float
    {
        const float norm = std::clamp((m - minMidi) / (maxMidi - minMidi), 0.0f, 1.0f);
        return plot.getBottom() - norm * plot.getHeight();
    };

    // Draw semitone grid lines and note labels
    const float rowH = plot.getHeight() / (maxMidi - minMidi);
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    for (int m = static_cast<int>(std::ceil(minMidi)); m <= static_cast<int>(std::floor(maxMidi)); ++m)
    {
        const float y = midiToY(static_cast<float>(m));
        const bool isOctave = (m % 12 == 0);
        const int pc = ((m % 12) + 12) % 12;
        const bool inScale = (activeMask & (1u << pc)) != 0;

        if (m == hoveredMidi)
        {
            g.setColour(kSky.withAlpha(0.11f));
            g.fillRect(plot.getX() + 1.0f, std::max(plot.getY() + 1.0f, y - rowH * 0.5f),
                       plot.getWidth() - 2.0f, std::min(rowH, plot.getBottom() - y + rowH * 0.5f));
        }

        g.setColour(isOctave ? kBorderLight.withAlpha(0.65f)
                             : (inScale ? kCardBorder.withAlpha(0.45f) : kCardBorder.withAlpha(0.18f)));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX() + 1.0f, plot.getRight() - 1.0f);

        if (m % 2 == 0 || isOctave || m == hoveredMidi)
        {
            g.setColour(m == hoveredMidi ? kGoldBright
                                         : (isOctave ? kGold : (inScale ? kTextDim : kTextDim.withAlpha(0.40f))));
            g.drawText(NTune::Processor::midiToNoteName(m), 10, juce::roundToInt(y) - 6, 38, 12,
                       juce::Justification::centredRight);
        }
    }

    // Draw Target Pitch (gold) and Detected Pitch (cyan/amber) paths
    juce::Path targetPath;
    juce::Path detectedPath;
    bool targetOpen = false;
    bool detectedOpen = false;

    const int nPts = NTune::Processor::kHistorySize;
    for (int i = 0; i < nPts; ++i)
    {
        const float x = plot.getX() + (static_cast<float>(i) / static_cast<float>(nPts - 1)) * plot.getWidth();
        const float dm = pitchHistory[static_cast<size_t>(i)];
        const float tm = targetHistory[static_cast<size_t>(i)];

        if (tm > 20.0f)
        {
            const float y = midiToY(tm);
            if (!targetOpen) { targetPath.startNewSubPath(x, y); targetOpen = true; }
            else               targetPath.lineTo(x, y);
        }
        else
        {
            targetOpen = false;
        }

        if (dm > 20.0f)
        {
            const float y = midiToY(dm);
            if (!detectedOpen) { detectedPath.startNewSubPath(x, y); detectedOpen = true; }
            else                 detectedPath.lineTo(x, y);
        }
        else
        {
            detectedOpen = false;
        }
    }

    g.setColour(kGold.withAlpha(0.95f));
    g.strokePath(targetPath, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setColour(kCyan);
    g.strokePath(detectedPath, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Plot legend
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kCyan);
    g.drawText("DETECTED PITCH", static_cast<int>(plot.getRight()) - 206, static_cast<int>(plot.getY()) + 6, 98, 14,
               juce::Justification::centredRight);
    g.setColour(kGold);
    g.drawText("TARGET NOTE", static_cast<int>(plot.getRight()) - 98, static_cast<int>(plot.getY()) + 6, 90, 14,
               juce::Justification::centredRight);

    // Interactive OLED bottom-left HUD (zero overlap with top-right legend)
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    const juce::Rectangle<int> hudRect(static_cast<int>(plot.getX()) + 8,
                                       static_cast<int>(plot.getBottom()) - 18,
                                       380, 14);
    if (isDraggingGraph)
    {
        g.setColour(kGoldBright);
        const juce::String dragTxt = "RETUNE: " + juce::String(liveDragRetune, 1) + " ms   |   HUMANIZE: "
                                   + juce::String(static_cast<int>(std::round(liveDragHumanize))) + "%";
        g.drawText(dragTxt, hudRect, juce::Justification::centredLeft);
    }
    else if (hoveredMidi >= 0)
    {
        const int pc = ((hoveredMidi % 12) + 12) % 12;
        const bool inScale = (activeMask & (1u << pc)) != 0;
        g.setColour(kSky.brighter(0.2f));
        const juce::String hovTxt = NTune::Processor::midiToNoteName(hoveredMidi)
                                  + (inScale ? "  [LOCKED - CLICK TO MUTE]" : "  [MUTED - CLICK TO LOCK]");
        g.drawText(hovTxt, hudRect, juce::Justification::centredLeft);
    }
    else
    {
        g.setColour(kTextDim.withAlpha(0.65f));
        g.drawText("CLICK NOTE TO LOCK/MUTE   |   DRAG: RETUNE / HUMANIZE", hudRect, juce::Justification::centredLeft);
    }
}

juce::Rectangle<float> TuneOledDisplay::getPlotRect() const noexcept
{
    const auto b = getLocalBounds().toFloat();
    return { 52.0f, 40.0f, b.getWidth() - 64.0f, b.getHeight() - 50.0f };
}

void TuneOledDisplay::getMidiRange(float& minMidi, float& maxMidi) const noexcept
{
    float centerMidi = 64.0f;
    float sumM = 0.0f;
    int countM = 0;
    for (float m : pitchHistory)
    {
        if (m > 20.0f)
        {
            sumM += m;
            ++countM;
        }
    }
    if (countM > 0)
        centerMidi = std::round(sumM / static_cast<float>(countM));

    minMidi = centerMidi - 7.0f;
    maxMidi = centerMidi + 7.0f;
}

int TuneOledDisplay::yToMidiNote(float y) const noexcept
{
    const auto plot = getPlotRect();
    float minMidi = 57.0f;
    float maxMidi = 71.0f;
    getMidiRange(minMidi, maxMidi);
    const float norm = std::clamp((plot.getBottom() - y) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);
    return static_cast<int>(std::lround(minMidi + norm * (maxMidi - minMidi)));
}

void TuneOledDisplay::toggleNoteInScale(int pitchClass)
{
    auto& apvts = processor.getState();
    const int key = nbundle::dsp::loadInt(apvts, NTune::params::kKey, 0);
    const int scale = nbundle::dsp::loadInt(apvts, NTune::params::kScale, 1);
    int mask = nbundle::dsp::loadInt(apvts, NTune::params::kScaleMask, 4095);

    if (scale != NTune::params::kScaleCustom)
    {
        mask = static_cast<int>(NTune::Processor::getActiveNoteMask(key, scale, mask));
        nbundle::dsp::setParamPlain(apvts, NTune::params::kScale, static_cast<float>(NTune::params::kScaleCustom));
    }

    const int nextMask = mask ^ (1 << (((pitchClass % 12) + 12) % 12));
    nbundle::dsp::setParamPlain(apvts, NTune::params::kScaleMask, static_cast<float>(nextMask));

    if (onParameterChanged)
        onParameterChanged();
    repaint();
}

void TuneOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const auto plot = getPlotRect();
    if (e.position.y >= plot.getY() && e.position.y <= plot.getBottom() && e.position.x <= plot.getRight())
        hoveredMidi = yToMidiNote(e.position.y);
    else
        hoveredMidi = -1;
    repaint();
}

void TuneOledDisplay::mouseExit(const juce::MouseEvent&)
{
    hoveredMidi = -1;
    repaint();
}

void TuneOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const auto plot = getPlotRect();
    isDraggingGraph = false;
    dragStartPos = e.position;

    auto& apvts = processor.getState();
    dragStartRetune = nbundle::dsp::loadFloat(apvts, NTune::params::kRetuneSpeed, 25.0f);
    dragStartHumanize = nbundle::dsp::loadFloat(apvts, NTune::params::kHumanize, 20.0f);
    liveDragRetune = dragStartRetune;
    liveDragHumanize = dragStartHumanize;

    if (e.position.y >= plot.getY() && e.position.y <= plot.getBottom() && e.position.x <= plot.getRight())
        hoveredMidi = yToMidiNote(e.position.y);
    repaint();
}

void TuneOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    const auto plot = getPlotRect();
    if (dragStartPos.x < plot.getX() || dragStartPos.y < plot.getY() || dragStartPos.y > plot.getBottom())
        return;

    const float dist = e.position.getDistanceFrom(dragStartPos);
    if (!isDraggingGraph && dist < 4.0f)
        return;

    isDraggingGraph = true;
    const float dx = e.position.x - dragStartPos.x;
    const float dy = e.position.y - dragStartPos.y;

    liveDragRetune = std::clamp(dragStartRetune + dx * 0.25f, 0.0f, 100.0f);
    liveDragHumanize = std::clamp(dragStartHumanize - dy * 0.50f, 0.0f, 100.0f);

    auto& apvts = processor.getState();
    nbundle::dsp::setParamPlain(apvts, NTune::params::kRetuneSpeed, liveDragRetune);
    nbundle::dsp::setParamPlain(apvts, NTune::params::kHumanize, liveDragHumanize);

    if (onParameterChanged)
        onParameterChanged();
    repaint();
}

void TuneOledDisplay::mouseUp(const juce::MouseEvent& e)
{
    const auto plot = getPlotRect();
    if (!isDraggingGraph)
    {
        if (e.position.y >= plot.getY() && e.position.y <= plot.getBottom() && e.position.x <= plot.getRight())
        {
            const int m = yToMidiNote(e.position.y);
            const int pc = ((m % 12) + 12) % 12;
            toggleNoteInScale(pc);
        }
    }
    isDraggingGraph = false;
    repaint();
}

//==============================================================================
// NTuneAudioProcessorEditor
//==============================================================================
NTuneAudioProcessorEditor::NTuneAudioProcessorEditor(NTuneAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);
    auto& apvts = processor.getState();

    // Header
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "eab354");
    powerBtn.getProperties().set("solidOn", true);
    powerAtt = std::make_unique<ButtonAttachment>(apvts, NTune::params::kPower, powerBtn);
    addAndMakeVisible(powerBtn);

    prevPresetBtn.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->step(-1);
    };
    addAndMakeVisible(prevPresetBtn);

    nextPresetBtn.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->step(1);
    };
    addAndMakeVisible(nextPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.getProperties().set("accent", "eab354");
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("accent", "eab354");
    slotBBtn.getProperties().set("accent", "eab354");
    slotABtn.onClick = [this] { processor.selectSlot(false); refreshControlStates(); };
    slotBBtn.onClick = [this] { processor.selectSlot(true); refreshControlStates(); };
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(slotABtn);
    addAndMakeVisible(copyABBtn);
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    liveModeBtn.getProperties().set("accent", "42c288");
    liveModeBtn.setTooltip("Toggle Studio (64 ms) vs Low-Latency Live (~15 ms) tracking mode");
    liveModeAtt = std::make_unique<ButtonAttachment>(apvts, NTune::params::kLiveMode, liveModeBtn);
    addAndMakeVisible(liveModeBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<TuneOledDisplay>(processor);
    oledDisplay->onParameterChanged = [this] { refreshControlStates(); repaint(); };
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: Pitch Correction
    for (int i = 0; i < NTune::params::kKeyCount; ++i)
    {
        auto& b = keyBtns[static_cast<size_t>(i)];
        b.setButtonText(NTune::params::kKeyNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "eab354");
        b.onClick = [this, i]
        {
            auto& st = processor.getState();
            const int scale = nbundle::dsp::loadInt(st, NTune::params::kScale, 1);
            if (scale == NTune::params::kScaleCustom)
            {
                const int mask = nbundle::dsp::loadInt(st, NTune::params::kScaleMask, 4095);
                const int nextMask = mask ^ (1 << i);
                nbundle::dsp::setParamPlain(st, NTune::params::kScaleMask, static_cast<float>(nextMask));
            }
            else
            {
                nbundle::dsp::setParamPlain(st, NTune::params::kKey, static_cast<float>(i));
            }
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    for (int i = 0; i < NTune::params::kScaleCount; ++i)
    {
        auto& b = scaleBtns[static_cast<size_t>(i)];
        b.setButtonText(NTune::params::kScaleShortNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", i == NTune::params::kScaleBypass ? "e05252"
                                        : (i == NTune::params::kScaleCustom ? "eab354" : "4ea8e8"));
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NTune::params::kScale, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    for (int i = 0; i < NTune::params::kVoiceRangeCount; ++i)
    {
        auto& b = voiceRangeBtns[static_cast<size_t>(i)];
        b.setButtonText(NTune::params::kVoiceRangeShortNames[static_cast<size_t>(i)]);
        b.getProperties().set("accent", "42b8d4");
        b.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NTune::params::kVoiceRange, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(b);
    }

    detectKeyBtn.getProperties().set("accent", "eab354");
    detectKeyBtn.setTooltip("Detect Key & Major/Minor scale from recent vocal audio");
    detectKeyBtn.onClick = [this]
    {
        int detKey = 0;
        int detScale = 1;
        if (processor.getDsp().detectKeyAndScale(detKey, detScale))
        {
            processor.getUndoManager().beginNewTransaction("Auto Detect Key");
            auto& st = processor.getState();
            nbundle::dsp::setParamPlain(st, NTune::params::kKey, static_cast<float>(detKey));
            nbundle::dsp::setParamPlain(st, NTune::params::kScale, static_cast<float>(detScale));
            detectKeyFeedback = "DETECTED: "
                + juce::String(NTune::params::kKeyNames[static_cast<size_t>(std::clamp(detKey, 0, 11))])
                + " " + juce::String(NTune::params::kScaleNames[static_cast<size_t>(std::clamp(detScale, 0, NTune::params::kScaleCount - 1))]).toUpperCase();
            detectKeyFeedbackTicks = 90; // ~3 s at 30 Hz
            refreshControlStates();
        }
        else
        {
            detectKeyFeedback = "SING / PLAY AUDIO FIRST TO DETECT KEY";
            detectKeyFeedbackTicks = 60;
        }
        repaint();
    };
    addAndMakeVisible(detectKeyBtn);

    midiTargetBtn.getProperties().set("accent", "c78cff");
    midiTargetBtn.setTooltip("Override scale target pitch with incoming MIDI notes (last-note priority)");
    midiTargetAtt = std::make_unique<ButtonAttachment>(apvts, NTune::params::kMidiTarget, midiTargetBtn);
    addAndMakeVisible(midiTargetBtn);

    unvoicedBypassBtn.getProperties().set("accent", "42c288");
    unvoicedBypassBtn.setTooltip("Bypass pitch & formant shift on unvoiced consonants (s, sh, t, breath)");
    unvoicedBypassAtt = std::make_unique<ButtonAttachment>(apvts, NTune::params::kUnvoicedBypass, unvoicedBypassBtn);
    addAndMakeVisible(unvoicedBypassBtn);

    auto initKnob = [this](juce::Slider& s, const juce::String& accent, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        s.onValueChange = [this, &s]
        {
            repaint(s.getBounds().expanded(22, 18));
            if (&s == &retuneSpeedSlider)
                repaint(juce::Rectangle<int>(24, 532, 596, 42));
        };
        addAndMakeVisible(s);
    };

    initKnob(retuneSpeedSlider,    "eab354", 25.0);
    initKnob(amountSlider,         "42c288", 100.0);
    initKnob(toleranceSlider,      "f0a038", 0.0);
    initKnob(noteTransitionSlider, "42b8d4", 10.0);
    initKnob(humanizeSlider,       "4ea8e8", 20.0);
    initKnob(vibratoSlider,        "c78cff", 50.0);

    retuneSpeedAtt    = std::make_unique<SliderAttachment>(apvts, NTune::params::kRetuneSpeed, retuneSpeedSlider);
    amountAtt         = std::make_unique<SliderAttachment>(apvts, NTune::params::kAmount, amountSlider);
    toleranceAtt      = std::make_unique<SliderAttachment>(apvts, NTune::params::kTolerance, toleranceSlider);
    noteTransitionAtt = std::make_unique<SliderAttachment>(apvts, NTune::params::kNoteTransition, noteTransitionSlider);
    humanizeAtt       = std::make_unique<SliderAttachment>(apvts, NTune::params::kHumanize, humanizeSlider);
    vibratoAtt        = std::make_unique<SliderAttachment>(apvts, NTune::params::kVibrato, vibratoSlider);

    // Card 2: Formant & Tone
    initKnob(formantSlider,  "42b8d4", 0.0, true);
    initKnob(detuneSlider,   "f0a038", 0.0, true);
    initKnob(refPitchSlider, "eab354", 440.0, false);
    initKnob(mixSlider,      "42c288", 100.0);
    initKnob(outputSlider,   "eab354", 0.0, true);

    formantAtt  = std::make_unique<SliderAttachment>(apvts, NTune::params::kFormant, formantSlider);
    detuneAtt   = std::make_unique<SliderAttachment>(apvts, NTune::params::kDetune, detuneSlider);
    refPitchAtt = std::make_unique<SliderAttachment>(apvts, NTune::params::kRefPitch, refPitchSlider);
    mixAtt      = std::make_unique<SliderAttachment>(apvts, NTune::params::kMix, mixSlider);
    outputAtt   = std::make_unique<SliderAttachment>(apvts, NTune::params::kOutput, outputSlider);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nTune";
    adapter.listPresets = [this]
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
        {
            const auto& p = NTune::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = p.name;
            e.category = p.category;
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
    applyUiScale(nbundle::nearestScaleIndex(nbundle::loadSavedUiScale("nTune", 1.0f), kScales), false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NTuneAudioProcessorEditor::~NTuneAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NTuneAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nTune")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

void NTuneAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, static_cast<int>(kScales.size()) - 1);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(sc);
    setSize(kBaseW, kBaseH);
    if (persist)
        nbundle::saveUiScale("nTune", sc);
}

void NTuneAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nTune Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NTuneAudioProcessorEditor> safeThis(this);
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

void NTuneAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NTuneAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const int key = nbundle::dsp::loadInt(apvts, NTune::params::kKey, 0);
    const int scale = nbundle::dsp::loadInt(apvts, NTune::params::kScale, 1);
    const int customMask = nbundle::dsp::loadInt(apvts, NTune::params::kScaleMask, 4095);
    const uint16_t activeMask = NTune::Processor::getActiveNoteMask(key, scale, customMask);

    for (int i = 0; i < NTune::params::kKeyCount; ++i)
    {
        auto& b = keyBtns[static_cast<size_t>(i)];
        if (scale == NTune::params::kScaleCustom)
        {
            b.getProperties().set("accent", "eab354");
            b.setToggleState((customMask & (1 << i)) != 0, juce::dontSendNotification);
        }
        else if (scale == NTune::params::kScaleBypass)
        {
            b.getProperties().set("accent", "eab354");
            b.setToggleState(i == key, juce::dontSendNotification);
        }
        else
        {
            const bool isRoot = (i == key);
            const bool inScale = (activeMask & (1u << i)) != 0;
            b.getProperties().set("accent", isRoot ? "eab354" : "4ea8e8");
            b.setToggleState(inScale, juce::dontSendNotification);
        }
    }

    for (int i = 0; i < NTune::params::kScaleCount; ++i)
        scaleBtns[static_cast<size_t>(i)].setToggleState(i == scale, juce::dontSendNotification);

    const int voiceRange = nbundle::dsp::loadInt(apvts, NTune::params::kVoiceRange, 0);
    for (int i = 0; i < NTune::params::kVoiceRangeCount; ++i)
        voiceRangeBtns[static_cast<size_t>(i)].setToggleState(i == voiceRange, juce::dontSendNotification);

    const bool isLive = nbundle::dsp::loadBool(apvts, NTune::params::kLiveMode, false);
    liveModeBtn.setButtonText(isLive ? "LIVE" : "STUDIO");

    const bool tuningActive = (scale != NTune::params::kScaleBypass);
    retuneSpeedSlider.setEnabled(tuningActive);
    amountSlider.setEnabled(tuningActive);
    toleranceSlider.setEnabled(tuningActive);
    noteTransitionSlider.setEnabled(tuningActive);
    humanizeSlider.setEnabled(tuningActive);
    vibratoSlider.setEnabled(tuningActive);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());

    if (key != lastPaintedKey || scale != lastPaintedScale || customMask != lastPaintedMask)
    {
        lastPaintedKey = key;
        lastPaintedScale = scale;
        lastPaintedMask = customMask;
        repaint(juce::Rectangle<int>(24, 532, 596, 42));
    }
}

void NTuneAudioProcessorEditor::timerCallback()
{
    bool repaintCard1Info = false;
    if (detectKeyFeedbackTicks > 0)
    {
        if (--detectKeyFeedbackTicks == 0)
        {
            detectKeyFeedback.clear();
            repaintCard1Info = true;
        }
    }

    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          0.0f, false);
    refreshControlStates();

    if (repaintCard1Info)
        repaint(juce::Rectangle<int>(24, 532, 596, 42));

    const bool meterTextChanged = (currentMeters.voiced != lastPaintedMeters.voiced)
        || (currentMeters.voiced && (std::abs(currentMeters.detectedHz - lastPaintedMeters.detectedHz) > 0.05f
                                     || std::abs(currentMeters.targetMidi - lastPaintedMeters.targetMidi) > 0.05f
                                     || std::abs(currentMeters.corrCents - lastPaintedMeters.corrCents) > 0.4f));
    if (meterTextChanged)
    {
        lastPaintedMeters = currentMeters;
        repaint(juce::Rectangle<int>(656, 532, 460, 42));
    }
}

void NTuneAudioProcessorEditor::resized()
{
    // Top bar (y=0..48)
    powerBtn.setBounds(146, 11, 28, 26);
    prevPresetBtn.setBounds(184, 11, 26, 26);
    presetDisplay.setBounds(212, 10, 290, 28);
    nextPresetBtn.setBounds(504, 11, 26, 26);
    savePresetBtn.setBounds(536, 11, 50, 26);

    slotABtn.setBounds(602, 11, 26, 26);
    copyABBtn.setBounds(630, 11, 22, 26);
    slotBBtn.setBounds(654, 11, 26, 26);
    undoBtn.setBounds(694, 11, 48, 26);
    redoBtn.setBounds(744, 11, 48, 26);
    liveModeBtn.setBounds(990, 11, 78, 26);
    scaleBtn.setBounds(1076, 11, 52, 26);

    // Upper Deck (y=56..276)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 1030, 220);
    meterBridge.setBounds(1050, 56, 78, 220);

    // Card 1: Pitch Correction (x=12..632, y=286..588)
    detectKeyBtn.setBounds(310, 294, 96, 20);
    midiTargetBtn.setBounds(412, 294, 86, 20);
    unvoicedBypassBtn.setBounds(504, 294, 116, 20);

    for (int i = 0; i < NTune::params::kKeyCount; ++i)
        keyBtns[static_cast<size_t>(i)].setBounds(24 + i * 50, 322, 47, 22);

    for (int i = 0; i < NTune::params::kScaleCount; ++i)
        scaleBtns[static_cast<size_t>(i)].setBounds(24 + i * 86, 350, 80, 22);

    for (int i = 0; i < NTune::params::kVoiceRangeCount; ++i)
        voiceRangeBtns[static_cast<size_t>(i)].setBounds(80 + i * 136, 378, 130, 22);

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size = 64)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    placeKnob(retuneSpeedSlider,     74, 424, 58);
    placeKnob(amountSlider,         173, 424, 58);
    placeKnob(toleranceSlider,      272, 424, 58);
    placeKnob(noteTransitionSlider, 371, 424, 58);
    placeKnob(humanizeSlider,       470, 424, 58);
    placeKnob(vibratoSlider,        569, 424, 58);

    // Card 2: Formant & Tone (x=644..1128, y=286..588)
    placeKnob(formantSlider,  696, 394, 58);
    placeKnob(detuneSlider,   791, 394, 58);
    placeKnob(refPitchSlider, 886, 394, 58);
    placeKnob(mixSlider,      981, 394, 58);
    placeKnob(outputSlider,  1076, 394, 58);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NTuneAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 12, 4, 128, 40 }, "nTune", "PITCH & FORMANT");

    // Cards
    nbundle::drawCard(g, { 12,  286, 620, 302 }, "PITCH CORRECTION", kGold);
    nbundle::drawCard(g, { 644, 286, 484, 302 }, "FORMANT & TONE",   kCyan);

    // Voice range row label
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(kTextDim);
    g.drawText("RANGE", 24, 378, 52, 22, juce::Justification::centredLeft);

    // Knob readouts - Card 1
    nbundle::drawKnobReadout(g, retuneSpeedSlider,    "RETUNE",     nbundle::fmtMs(retuneSpeedSlider.getValue()));
    nbundle::drawKnobReadout(g, amountSlider,         "AMOUNT",     nbundle::fmtPct(amountSlider.getValue()));
    nbundle::drawKnobReadout(g, toleranceSlider,      "TOLERANCE",  fmtTolCents(toleranceSlider.getValue()));
    nbundle::drawKnobReadout(g, noteTransitionSlider, "TRANSITION", nbundle::fmtMs(noteTransitionSlider.getValue()));
    nbundle::drawKnobReadout(g, humanizeSlider,       "HUMANIZE",   nbundle::fmtPct(humanizeSlider.getValue()));
    nbundle::drawKnobReadout(g, vibratoSlider,        "VIBRATO",    nbundle::fmtPct(vibratoSlider.getValue()));

    // Knob readouts - Card 2
    nbundle::drawKnobReadout(g, formantSlider,  "FORMANT", fmtSt(formantSlider.getValue()));
    nbundle::drawKnobReadout(g, detuneSlider,   "DETUNE",  fmtCents(detuneSlider.getValue()));
    nbundle::drawKnobReadout(g, refPitchSlider, "A4 REF",  juce::String(refPitchSlider.getValue(), 1) + " Hz");
    nbundle::drawKnobReadout(g, mixSlider,      "MIX",     nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider,   "OUTPUT",  nbundle::fmtDb(outputSlider.getValue()));

    auto& apvts = processor.getState();
    const int key = nbundle::dsp::loadInt(apvts, NTune::params::kKey, 0);
    const int scale = nbundle::dsp::loadInt(apvts, NTune::params::kScale, 1);

    // Card 1 status well
    {
        const juce::Rectangle<int> infoBox(24, 532, 596, 42);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(infoBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(infoBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        const float retuneMs = static_cast<float>(retuneSpeedSlider.getValue());
        const juce::String feel = (scale == NTune::params::kScaleBypass) ? "MONITOR ONLY"
                                : (retuneMs < 3.0f ? "HARD-TUNE"
                                : (retuneMs < 25.0f ? "MODERN VOCAL" : "TRANSPARENT"));
        juce::String scaleDesc;
        if (scale == NTune::params::kScaleCustom)
        {
            const int customMask = nbundle::dsp::loadInt(apvts, NTune::params::kScaleMask, 4095);
            int noteCount = 0;
            for (int b = 0; b < 12; ++b)
                if ((customMask & (1 << b)) != 0) ++noteCount;
            scaleDesc = "SCALE: CUSTOM (" + juce::String(noteCount) + " NOTES)";
        }
        else
        {
            scaleDesc = "KEY: " + juce::String(NTune::params::kKeyNames[static_cast<size_t>(std::clamp(key, 0, 11))])
                      + " " + juce::String(NTune::params::kScaleNames[static_cast<size_t>(std::clamp(scale, 0, NTune::params::kScaleCount - 1))]).toUpperCase();
        }
        const juce::String infoStr = detectKeyFeedback.isNotEmpty()
            ? detectKeyFeedback
            : (scaleDesc + "   |   MODE: " + feel);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(detectKeyFeedback.isNotEmpty() ? kGoldBright : kTextMuted);
        g.drawFittedText(infoStr, infoBox.reduced(12, 2), juce::Justification::centredLeft, 1, 0.85f);
    }

    // Card 2 status well
    {
        const juce::Rectangle<int> infoBox(656, 532, 460, 42);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(infoBox.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(infoBox.toFloat().reduced(0.5f), 5.0f, 1.0f);

        const juce::String detStr = currentMeters.voiced
            ? (NTune::Processor::midiToNoteName(static_cast<int>(std::lround(currentMeters.detectedMidi)))
               + " (" + juce::String(currentMeters.detectedHz, 1) + " Hz)")
            : "--";
        const juce::String tgtStr = currentMeters.voiced
            ? NTune::Processor::midiToNoteName(static_cast<int>(std::lround(currentMeters.targetMidi)))
            : "--";
        const juce::String infoStr = "DETECTED: " + detStr
                                   + "   |   TARGET: " + tgtStr
                                   + "   |   CORR: " + fmtCents(currentMeters.corrCents);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        g.drawFittedText(infoStr, infoBox.reduced(12, 2), juce::Justification::centredLeft, 1, 0.85f);
    }
}

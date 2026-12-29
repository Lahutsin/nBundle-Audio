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
    graphCapBtn.setClickingTogglesState(true);
    graphCapBtn.getProperties().set("accent", "e05252");
    graphCapBtn.setTooltip("Arm Graph Pitch Capture while DAW transport plays");
    graphCapAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getState(), NTune::params::kGraphCapture, graphCapBtn);

    graphSegBtn.getProperties().set("accent", "eab354");
    graphSegBtn.setTooltip("Auto-segment captured pitch track into editable Melodyne-style note blobs");
    graphSegBtn.onClick = [this]
    {
        processor.getDsp().segmentCapturedPitchToBlobs();
        cachedBlobs = processor.getDsp().getGraphBlobs();
        selectedBlobIdx = cachedBlobs.empty() ? -1 : 0;
        repaint();
    };

    graphSplitBtn.getProperties().set("accent", "42b8d4");
    graphSplitBtn.setTooltip("Split selected note blob at its midpoint");
    graphSplitBtn.onClick = [this]
    {
        if (selectedBlobIdx >= 0 && selectedBlobIdx < static_cast<int>(cachedBlobs.size()))
        {
            const auto& b = cachedBlobs[static_cast<size_t>(selectedBlobIdx)];
            const double mid = 0.5 * (b.startSec + b.endSec);
            if (processor.getDsp().splitGraphBlob(selectedBlobIdx, mid))
            {
                cachedBlobs = processor.getDsp().getGraphBlobs();
                repaint();
            }
        }
    };

    graphJoinBtn.getProperties().set("accent", "42b8d4");
    graphJoinBtn.setTooltip("Join selected note blob with the next blob");
    graphJoinBtn.onClick = [this]
    {
        if (selectedBlobIdx >= 0 && selectedBlobIdx + 1 < static_cast<int>(cachedBlobs.size()))
        {
            if (processor.getDsp().joinGraphBlobs(selectedBlobIdx, selectedBlobIdx + 1))
            {
                cachedBlobs = processor.getDsp().getGraphBlobs();
                repaint();
            }
        }
    };

    graphClearBtn.getProperties().set("accent", "e05252");
    graphClearBtn.setTooltip("Clear all Graph Mode note blobs and captured pitch points");
    graphClearBtn.onClick = [this]
    {
        processor.getDsp().clearGraphBlobs();
        processor.getDsp().clearGraphCapture();
        cachedBlobs.clear();
        selectedBlobIdx = -1;
        repaint();
    };

    for (auto* b : { &graphCapBtn, &graphSegBtn, &graphSplitBtn, &graphJoinBtn, &graphClearBtn })
        addChildComponent(*b);
}

bool TuneOledDisplay::isGraphMode() const noexcept
{
    return nbundle::dsp::loadBool(processor.getState(), NTune::params::kGraphMode, false);
}

void TuneOledDisplay::resized()
{
    graphCapBtn.setBounds(118, 8, 52, 22);
    graphSegBtn.setBounds(176, 8, 74, 22);
    graphSplitBtn.setBounds(256, 8, 52, 22);
    graphJoinBtn.setBounds(314, 8, 48, 22);
    graphClearBtn.setBounds(368, 8, 54, 22);
}

void TuneOledDisplay::updateData(const NTune::MeterSnapshot& meters)
{
    latestMeters = meters;
    pitchHistory = processor.getDsp().getPitchHistory();
    targetHistory = processor.getDsp().getTargetHistory();
    const bool gm = isGraphMode();
    for (auto* b : { &graphCapBtn, &graphSegBtn, &graphSplitBtn, &graphJoinBtn, &graphClearBtn })
        b->setVisible(gm);
    if (gm)
    {
        cachedBlobs = processor.getDsp().getGraphBlobs();
        if (selectedBlobIdx >= static_cast<int>(cachedBlobs.size()))
            selectedBlobIdx = cachedBlobs.empty() ? -1 : static_cast<int>(cachedBlobs.size()) - 1;
        graphSplitBtn.setEnabled(selectedBlobIdx >= 0);
        graphJoinBtn.setEnabled(selectedBlobIdx >= 0 && selectedBlobIdx + 1 < static_cast<int>(cachedBlobs.size()));
    }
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

    const bool graphMode = isGraphMode();
    if (graphMode)
    {
        drawPill(12, 8, 98, 22, "GRAPH MODE", kCyan);

        const int capPts = processor.getDsp().getCapturedPointCount();
        juce::String rightStatus;
        if (selectedBlobIdx >= 0 && selectedBlobIdx < static_cast<int>(cachedBlobs.size()))
        {
            const auto& sb = cachedBlobs[static_cast<size_t>(selectedBlobIdx)];
            const int noteInt = static_cast<int>(std::lround(sb.targetMidi));
            const int fineCt = static_cast<int>(std::lround((sb.targetMidi - static_cast<float>(noteInt)) * 100.0f));
            rightStatus = "BLOB " + juce::String(selectedBlobIdx + 1) + "/" + juce::String(static_cast<int>(cachedBlobs.size()))
                        + "  |  " + NTune::Processor::midiToNoteName(noteInt) + " " + fmtCents(fineCt)
                        + "  |  VIB " + juce::String(static_cast<int>(std::lround(sb.vibratoScale * 100.0f))) + "%"
                        + "  |  FMT " + fmtSt(sb.formantShiftSt)
                        + "  |  GAIN " + nbundle::fmtDb(sb.gainDb, true);
        }
        else
        {
            rightStatus = "BLOBS: " + juce::String(static_cast<int>(cachedBlobs.size()))
                        + "   |   CAPTURED PTS: " + juce::String(capPts);
        }
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(kGoldBright);
        g.drawFittedText(rightStatus, 434, 8, static_cast<int>(b.getWidth()) - 446, 22,
                         juce::Justification::centredRight, 1, 0.85f);
    }
    else
    {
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

    if (graphMode)
    {
        // Vertical timeline grid
        double t0 = 0.0, t1 = 6.0;
        getGraphTimeRange(t0, t1);
        const double span = std::max(1.0, t1 - t0);
        const double stepSec = (span <= 4.0) ? 0.5 : (span <= 12.0 ? 1.0 : 2.0);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        for (double t = std::ceil(t0 / stepSec) * stepSec; t < t1; t += stepSec)
        {
            const float x = timeSecToX(t);
            g.setColour(kCardBorder.withAlpha(0.28f));
            g.drawVerticalLine(juce::roundToInt(x), plot.getY() + 1.0f, plot.getBottom() - 1.0f);
            g.setColour(kTextDim.withAlpha(0.65f));
            g.drawText(juce::String(t, 1) + "s", juce::roundToInt(x) + 3, static_cast<int>(plot.getY()) + 3, 34, 12,
                       juce::Justification::centredLeft);
        }

        // Draw Melodyne-style Note Blobs
        g.saveState();
        g.reduceClipRegion(plot.toNearestInt().reduced(1));
        for (int i = 0; i < static_cast<int>(cachedBlobs.size()); ++i)
        {
            const auto& blob = cachedBlobs[static_cast<size_t>(i)];
            const float x1 = timeSecToX(blob.startSec);
            const float x2 = std::max(x1 + 10.0f, timeSecToX(blob.endSec));
            const float yDet = midiToY(blob.detectedMidi);
            const float yTgt = midiToY(blob.targetMidi);
            const float blobH = std::clamp(rowH * 0.82f, 10.0f, 18.0f);

            // Detected pitch ghost & vertical pitch shift tether
            if (std::abs(blob.targetMidi - blob.detectedMidi) > 0.05f)
            {
                g.setColour(kCyan.withAlpha(0.28f));
                g.drawLine(x1, yDet, x2, yDet, 1.5f);
                g.drawLine(0.5f * (x1 + x2), yDet, 0.5f * (x1 + x2), yTgt, 1.2f);
            }

            const bool isSel = (i == selectedBlobIdx);
            const bool isAct = (i == latestMeters.activeGraphBlobIndex);
            const juce::Rectangle<float> br(x1, yTgt - blobH * 0.5f, x2 - x1, blobH);
            const juce::Colour fillCol = blob.muted ? kTextDim
                                       : (isAct ? kEmerald : (isSel ? kGoldBright : kGold));

            g.setColour(fillCol.withAlpha(blob.muted ? 0.14f : (isSel ? 0.42f : 0.28f)));
            g.fillRoundedRectangle(br, 5.0f);
            g.setColour(fillCol.withAlpha(blob.muted ? 0.55f : 0.95f));
            g.drawRoundedRectangle(br, 5.0f, isSel ? 1.8f : 1.2f);

            if (blob.muted)
                g.drawLine(br.getX() + 3.0f, br.getCentreY(), br.getRight() - 3.0f, br.getCentreY(), 1.2f);

            if (br.getWidth() > 28.0f)
            {
                g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
                g.setColour(blob.muted ? kTextDim : kTextMain);
                const juce::String lbl = NTune::Processor::midiToNoteName(static_cast<int>(std::lround(blob.targetMidi)));
                g.drawFittedText(lbl, br.toNearestInt().reduced(3, 0), juce::Justification::centred, 1);
            }
        }
        g.restoreState();

        // Bottom HUD for Graph Mode
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        const juce::Rectangle<int> hudRect(static_cast<int>(plot.getX()) + 8,
                                           static_cast<int>(plot.getBottom()) - 18,
                                           static_cast<int>(plot.getWidth()) - 16, 14);
        g.setColour(cachedBlobs.empty() ? kGold.withAlpha(0.85f) : kTextDim.withAlpha(0.75f));
        const juce::String hint = cachedBlobs.empty()
            ? "ARM CAP + PLAY DAW -> CLICK SEGMENT   |   OR DOUBLE-CLICK TIMELINE TO ADD A NOTE BLOB"
            : "DRAG BLOB: PITCH (SHIFT: CENTS)  |  DBL-CLICK: ADD / SNAP SCALE  |  RIGHT-CLICK: DRIFT/VIB/FORMANT/SPLIT  |  WHEEL: GAIN";
        g.drawFittedText(hint, hudRect, juce::Justification::centredLeft, 1, 0.85f);
        return;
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
    if (isGraphMode() && !cachedBlobs.empty())
    {
        float lo = 127.0f, hi = 0.0f;
        for (const auto& b : cachedBlobs)
        {
            lo = std::min({ lo, b.detectedMidi, b.targetMidi });
            hi = std::max({ hi, b.detectedMidi, b.targetMidi });
        }
        const float center = 0.5f * (lo + hi);
        const float half = std::max(7.0f, 0.5f * (hi - lo) + 2.5f);
        minMidi = std::floor(center - half);
        maxMidi = std::ceil(center + half);
        return;
    }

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

void TuneOledDisplay::getGraphTimeRange(double& startSec, double& endSec) const noexcept
{
    if (cachedBlobs.empty())
    {
        startSec = 0.0;
        endSec = 6.0;
        return;
    }
    double lo = cachedBlobs.front().startSec;
    double hi = cachedBlobs.front().endSec;
    for (const auto& b : cachedBlobs)
    {
        lo = std::min(lo, b.startSec);
        hi = std::max(hi, b.endSec);
    }
    startSec = std::max(0.0, lo - 0.25);
    endSec = std::max(startSec + 4.0, hi + 0.5);
}

float TuneOledDisplay::yToMidiFloat(float y) const noexcept
{
    const auto plot = getPlotRect();
    float minMidi = 57.0f, maxMidi = 71.0f;
    getMidiRange(minMidi, maxMidi);
    const float norm = std::clamp((plot.getBottom() - y) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);
    return minMidi + norm * (maxMidi - minMidi);
}

int TuneOledDisplay::yToMidiNote(float y) const noexcept
{
    return static_cast<int>(std::lround(yToMidiFloat(y)));
}

double TuneOledDisplay::xToTimeSec(float x) const noexcept
{
    const auto plot = getPlotRect();
    double t0 = 0.0, t1 = 6.0;
    getGraphTimeRange(t0, t1);
    const double norm = std::clamp(static_cast<double>(x - plot.getX()) / std::max(1.0, static_cast<double>(plot.getWidth())), 0.0, 1.0);
    return t0 + norm * (t1 - t0);
}

float TuneOledDisplay::timeSecToX(double t) const noexcept
{
    const auto plot = getPlotRect();
    double t0 = 0.0, t1 = 6.0;
    getGraphTimeRange(t0, t1);
    const double norm = (t - t0) / std::max(0.01, t1 - t0);
    return plot.getX() + static_cast<float>(norm) * plot.getWidth();
}

int TuneOledDisplay::hitTestGraphBlob(juce::Point<float> pos) const noexcept
{
    const auto plot = getPlotRect();
    if (!plot.contains(pos)) return -1;
    float minMidi = 57.0f, maxMidi = 71.0f;
    getMidiRange(minMidi, maxMidi);
    const float rowH = plot.getHeight() / std::max(1.0f, maxMidi - minMidi);
    const float blobH = std::clamp(rowH * 0.85f, 12.0f, 20.0f);

    for (int i = 0; i < static_cast<int>(cachedBlobs.size()); ++i)
    {
        const auto& b = cachedBlobs[static_cast<size_t>(i)];
        const float x1 = timeSecToX(b.startSec);
        const float x2 = std::max(x1 + 10.0f, timeSecToX(b.endSec));
        const float norm = std::clamp((b.targetMidi - minMidi) / (maxMidi - minMidi), 0.0f, 1.0f);
        const float yTgt = plot.getBottom() - norm * plot.getHeight();
        const juce::Rectangle<float> br(x1 - 2.0f, yTgt - blobH * 0.65f, (x2 - x1) + 4.0f, blobH * 1.3f);
        if (br.contains(pos))
            return i;
    }
    return -1;
}

void TuneOledDisplay::showGraphBlobMenu(int blobIdx, double clickTimeSec)
{
    if (blobIdx < 0 || blobIdx >= static_cast<int>(cachedBlobs.size())) return;
    const auto blob = cachedBlobs[static_cast<size_t>(blobIdx)];

    juce::PopupMenu menu;
    menu.addItem(1, "Snap to Active Scale");
    menu.addItem(2, blob.muted ? "Unmute Blob" : "Mute Blob");
    menu.addItem(3, "Split Blob Here");
    menu.addItem(4, "Join with Next Blob", blobIdx + 1 < static_cast<int>(cachedBlobs.size()));
    menu.addSeparator();

    juce::PopupMenu driftMenu;
    driftMenu.addItem(10, "0% (Flat Center)", true, blob.pitchDriftScale < 0.25f);
    driftMenu.addItem(11, "50% (Natural)", true, blob.pitchDriftScale >= 0.25f && blob.pitchDriftScale < 0.75f);
    driftMenu.addItem(12, "100% (Original Drift)", true, blob.pitchDriftScale >= 0.75f);
    menu.addSubMenu("Pitch Drift", driftMenu);

    juce::PopupMenu vibMenu;
    vibMenu.addItem(20, "0% (Flat)", true, blob.vibratoScale < 0.25f);
    vibMenu.addItem(21, "50% (Tamed)", true, blob.vibratoScale >= 0.25f && blob.vibratoScale < 0.75f);
    vibMenu.addItem(22, "100% (Natural)", true, blob.vibratoScale >= 0.75f && blob.vibratoScale < 1.25f);
    vibMenu.addItem(23, "150% (Enhanced)", true, blob.vibratoScale >= 1.25f);
    menu.addSubMenu("Vibrato Depth", vibMenu);

    juce::PopupMenu fmtMenu;
    for (int i = 0; i < 5; ++i)
    {
        const float st = static_cast<float>((i - 2) * 2);
        fmtMenu.addItem(30 + i, fmtSt(st), true, std::abs(blob.formantShiftSt - st) < 0.5f);
    }
    menu.addSubMenu("Per-Note Formant", fmtMenu);

    juce::PopupMenu gainMenu;
    for (int i = 0; i < 5; ++i)
    {
        const float db = static_cast<float>((i - 2) * 3);
        gainMenu.addItem(40 + i, nbundle::fmtDb(db, true), true, std::abs(blob.gainDb - db) < 0.5f);
    }
    menu.addSubMenu("Per-Note Gain", gainMenu);

    menu.addSeparator();
    menu.addItem(90, "Delete Blob");

    juce::Component::SafePointer<TuneOledDisplay> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safeThis, blobIdx, clickTimeSec](int choice)
    {
        if (safeThis == nullptr || choice <= 0) return;
        auto blobs = safeThis->processor.getDsp().getGraphBlobs();
        if (blobIdx < 0 || blobIdx >= static_cast<int>(blobs.size())) return;
        auto b = blobs[static_cast<size_t>(blobIdx)];

        if (choice == 1)
        {
            auto& apvts = safeThis->processor.getState();
            const int key = nbundle::dsp::loadInt(apvts, NTune::params::kKey, 0);
            const int scale = nbundle::dsp::loadInt(apvts, NTune::params::kScale, 1);
            const int mask = nbundle::dsp::loadInt(apvts, NTune::params::kScaleMask, 4095);
            b.targetMidi = static_cast<float>(NTune::Processor::quantizeMidiNote(b.detectedMidi, key, scale, mask));
            safeThis->processor.getDsp().editGraphBlob(blobIdx, b.targetMidi, b.pitchDriftScale, b.vibratoScale, b.formantShiftSt, b.gainDb, b.muted);
        }
        else if (choice == 2)
            safeThis->processor.getDsp().editGraphBlob(blobIdx, b.targetMidi, b.pitchDriftScale, b.vibratoScale, b.formantShiftSt, b.gainDb, !b.muted);
        else if (choice == 3)
            safeThis->processor.getDsp().splitGraphBlob(blobIdx, clickTimeSec);
        else if (choice == 4)
            safeThis->processor.getDsp().joinGraphBlobs(blobIdx, blobIdx + 1);
        else if (choice >= 10 && choice <= 12)
            safeThis->processor.getDsp().editGraphBlob(blobIdx, b.targetMidi, static_cast<float>(choice - 10) * 0.5f, b.vibratoScale, b.formantShiftSt, b.gainDb, b.muted);
        else if (choice >= 20 && choice <= 23)
            safeThis->processor.getDsp().editGraphBlob(blobIdx, b.targetMidi, b.pitchDriftScale, static_cast<float>(choice - 20) * 0.5f, b.formantShiftSt, b.gainDb, b.muted);
        else if (choice >= 30 && choice <= 34)
            safeThis->processor.getDsp().editGraphBlob(blobIdx, b.targetMidi, b.pitchDriftScale, b.vibratoScale, static_cast<float>((choice - 32) * 2), b.gainDb, b.muted);
        else if (choice >= 40 && choice <= 44)
            safeThis->processor.getDsp().editGraphBlob(blobIdx, b.targetMidi, b.pitchDriftScale, b.vibratoScale, b.formantShiftSt, static_cast<float>((choice - 42) * 3), b.muted);
        else if (choice == 90)
        {
            blobs.erase(blobs.begin() + blobIdx);
            safeThis->processor.getDsp().setGraphBlobs(blobs);
            safeThis->selectedBlobIdx = blobs.empty() ? -1 : std::min(blobIdx, static_cast<int>(blobs.size()) - 1);
        }

        safeThis->cachedBlobs = safeThis->processor.getDsp().getGraphBlobs();
        safeThis->repaint();
    });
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
    draggedBlobIdx = -1;
    dragStartPos = e.position;

    if (isGraphMode())
    {
        const int hit = hitTestGraphBlob(e.position);
        selectedBlobIdx = hit;
        if (hit >= 0)
        {
            if (e.mods.isRightButtonDown())
            {
                showGraphBlobMenu(hit, xToTimeSec(e.position.x));
                repaint();
                return;
            }
            draggedBlobIdx = hit;
            dragBlobStartMidi = cachedBlobs[static_cast<size_t>(hit)].targetMidi;
        }
        repaint();
        return;
    }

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
    if (isGraphMode())
    {
        if (draggedBlobIdx >= 0 && draggedBlobIdx < static_cast<int>(cachedBlobs.size()))
        {
            float newMidi = yToMidiFloat(e.position.y);
            if (!e.mods.isShiftDown())
                newMidi = std::round(newMidi);
            newMidi = std::clamp(newMidi, 24.0f, 108.0f);
            auto& b = cachedBlobs[static_cast<size_t>(draggedBlobIdx)];
            b.targetMidi = newMidi;
            processor.getDsp().editGraphBlob(draggedBlobIdx, b.targetMidi, b.pitchDriftScale,
                                             b.vibratoScale, b.formantShiftSt, b.gainDb, b.muted);
            repaint();
        }
        return;
    }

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
    if (isGraphMode())
    {
        draggedBlobIdx = -1;
        repaint();
        return;
    }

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

void TuneOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (!isGraphMode()) return;
    const auto plot = getPlotRect();
    if (!plot.contains(e.position)) return;

    const int hit = hitTestGraphBlob(e.position);
    if (hit >= 0 && hit < static_cast<int>(cachedBlobs.size()))
    {
        // Snap blob to nearest active scale note
        auto& apvts = processor.getState();
        const int key = nbundle::dsp::loadInt(apvts, NTune::params::kKey, 0);
        const int scale = nbundle::dsp::loadInt(apvts, NTune::params::kScale, 1);
        const int mask = nbundle::dsp::loadInt(apvts, NTune::params::kScaleMask, 4095);
        auto b = cachedBlobs[static_cast<size_t>(hit)];
        b.targetMidi = static_cast<float>(NTune::Processor::quantizeMidiNote(b.detectedMidi, key, scale, mask));
        processor.getDsp().editGraphBlob(hit, b.targetMidi, b.pitchDriftScale, b.vibratoScale,
                                         b.formantShiftSt, b.gainDb, b.muted);
        cachedBlobs = processor.getDsp().getGraphBlobs();
        repaint();
        return;
    }

    // Create new 0.5s editable note blob at cursor
    const double t = std::max(0.0, xToTimeSec(e.position.x));
    const float m = std::round(yToMidiFloat(e.position.y));
    NTune::GraphNoteBlob nb;
    nb.startSec = t;
    nb.endSec = t + 0.5;
    nb.detectedMidi = m;
    nb.targetMidi = m;
    auto blobs = processor.getDsp().getGraphBlobs();
    blobs.push_back(nb);
    std::sort(blobs.begin(), blobs.end(), [](const auto& a, const auto& b) { return a.startSec < b.startSec; });
    processor.getDsp().setGraphBlobs(blobs);
    cachedBlobs = processor.getDsp().getGraphBlobs();
    for (int i = 0; i < static_cast<int>(cachedBlobs.size()); ++i)
        if (std::abs(cachedBlobs[static_cast<size_t>(i)].startSec - t) < 0.001) { selectedBlobIdx = i; break; }
    repaint();
}

void TuneOledDisplay::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!isGraphMode()) return;
    const int hit = hitTestGraphBlob(e.position);
    if (hit < 0 || hit >= static_cast<int>(cachedBlobs.size())) return;

    auto b = cachedBlobs[static_cast<size_t>(hit)];
    if (e.mods.isAltDown())
        b.formantShiftSt = std::clamp(b.formantShiftSt + wheel.deltaY * 4.0f, -12.0f, 12.0f);
    else if (e.mods.isShiftDown())
        b.vibratoScale = std::clamp(b.vibratoScale + wheel.deltaY * 0.5f, 0.0f, 2.0f);
    else
        b.gainDb = std::clamp(b.gainDb + wheel.deltaY * 4.0f, -24.0f, 12.0f);

    processor.getDsp().editGraphBlob(hit, b.targetMidi, b.pitchDriftScale, b.vibratoScale,
                                     b.formantShiftSt, b.gainDb, b.muted);
    cachedBlobs = processor.getDsp().getGraphBlobs();
    selectedBlobIdx = hit;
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

    graphModeBtn.setClickingTogglesState(true);
    graphModeBtn.getProperties().set("accent", "42b8d4");
    graphModeBtn.setTooltip("Toggle Melodyne-style Piano-Roll Graph Mode (Note-Blob Editor)");
    graphModeAtt = std::make_unique<ButtonAttachment>(apvts, NTune::params::kGraphMode, graphModeBtn);
    addAndMakeVisible(graphModeBtn);

    justIntBtn.setClickingTogglesState(true);
    justIntBtn.getProperties().set("accent", "42c288");
    justIntBtn.setTooltip("Apply Pure Just Intonation microtonal intervals relative to active Key");
    justIntAtt = std::make_unique<ButtonAttachment>(apvts, NTune::params::kJustIntonation, justIntBtn);
    addAndMakeVisible(justIntBtn);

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

    // Card 2: Formant & Tone / 4-Voice Poly Harmony
    toneTabBtn.getProperties().set("accent", "42b8d4");
    harmonyTabBtn.getProperties().set("accent", "c78cff");
    toneTabBtn.onClick = [this] { setCard2HarmonyTab(false); };
    harmonyTabBtn.onClick = [this] { setCard2HarmonyTab(true); };
    addAndMakeVisible(toneTabBtn);
    addAndMakeVisible(harmonyTabBtn);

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

    static constexpr std::array<const char*, 3> kHarmNames { "OFF", "INTERVALS", "MIDI CHORD" };
    for (int i = 0; i < 3; ++i)
    {
        auto& hb = harmonyModeBtns[static_cast<size_t>(i)];
        hb.setButtonText(kHarmNames[static_cast<size_t>(i)]);
        hb.getProperties().set("accent", i == 0 ? "7a8290" : "c78cff");
        hb.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NTune::params::kHarmonyMode, static_cast<float>(i));
            refreshControlStates();
        };
        addChildComponent(hb);
    }

    auto initHiddenKnob = [this](juce::Slider& s, const juce::String& accent, double defVal, bool bipolar = false)
    {
        nbundle::configureRotary(s, accent, bipolar, defVal);
        s.onValueChange = [this, &s] { repaint(s.getBounds().expanded(22, 18)); };
        addChildComponent(s);
    };
    initHiddenKnob(harmonyMixSlider,    "c78cff", 0.0,  false);
    initHiddenKnob(harmonySpreadSlider, "42b8d4", 75.0, false);
    initHiddenKnob(harmonyVoice1Slider, "eab354", 4.0,  true);
    initHiddenKnob(harmonyVoice2Slider, "42c288", 7.0,  true);

    harmonyMixAtt    = std::make_unique<SliderAttachment>(apvts, NTune::params::kHarmonyMix, harmonyMixSlider);
    harmonySpreadAtt = std::make_unique<SliderAttachment>(apvts, NTune::params::kHarmonySpread, harmonySpreadSlider);
    harmonyVoice1Att = std::make_unique<SliderAttachment>(apvts, NTune::params::kHarmonyVoice1, harmonyVoice1Slider);
    harmonyVoice2Att = std::make_unique<SliderAttachment>(apvts, NTune::params::kHarmonyVoice2, harmonyVoice2Slider);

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

void NTuneAudioProcessorEditor::setCard2HarmonyTab(bool showHarmony)
{
    showHarmonyTab = showHarmony;
    for (auto* s : { &formantSlider, &detuneSlider, &refPitchSlider, &mixSlider, &outputSlider })
        s->setVisible(!showHarmonyTab);
    for (auto& b : harmonyModeBtns)
        b.setVisible(showHarmonyTab);
    for (auto* s : { &harmonyMixSlider, &harmonySpreadSlider, &harmonyVoice1Slider, &harmonyVoice2Slider })
        s->setVisible(showHarmonyTab);
    refreshControlStates();
    repaint(juce::Rectangle<int>(644, 286, 484, 302));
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

    toneTabBtn.setToggleState(!showHarmonyTab, juce::dontSendNotification);
    harmonyTabBtn.setToggleState(showHarmonyTab, juce::dontSendNotification);
    const int harmMode = nbundle::dsp::loadInt(apvts, NTune::params::kHarmonyMode, 0);
    for (int i = 0; i < 3; ++i)
        harmonyModeBtns[static_cast<size_t>(i)].setToggleState(i == harmMode, juce::dontSendNotification);
    const bool harmActive = (harmMode > 0);
    harmonyMixSlider.setEnabled(harmActive);
    harmonySpreadSlider.setEnabled(harmActive);
    harmonyVoice1Slider.setEnabled(harmMode == 1);
    harmonyVoice2Slider.setEnabled(harmMode == 1);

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
    graphModeBtn.setBounds(816, 11, 74, 26);
    justIntBtn.setBounds(896, 11, 84, 26);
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

    // Card 2: Formant & Tone / 4-Voice Poly Harmony (x=644..1128, y=286..588)
    toneTabBtn.setBounds(966, 294, 64, 20);
    harmonyTabBtn.setBounds(1034, 294, 82, 20);

    placeKnob(formantSlider,  696, 394, 58);
    placeKnob(detuneSlider,   791, 394, 58);
    placeKnob(refPitchSlider, 886, 394, 58);
    placeKnob(mixSlider,      981, 394, 58);
    placeKnob(outputSlider,  1076, 394, 58);

    for (int i = 0; i < 3; ++i)
        harmonyModeBtns[static_cast<size_t>(i)].setBounds(664 + i * 150, 336, 142, 24);
    placeKnob(harmonyMixSlider,    718, 412, 58);
    placeKnob(harmonySpreadSlider, 830, 412, 58);
    placeKnob(harmonyVoice1Slider, 942, 412, 58);
    placeKnob(harmonyVoice2Slider, 1054, 412, 58);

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
    nbundle::drawCard(g, { 644, 286, 484, 302 }, showHarmonyTab ? "4-VOICE HARMONY ENGINE" : "FORMANT & TONE",
                      showHarmonyTab ? juce::Colour(0xffc78cff) : kCyan);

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
    if (showHarmonyTab)
    {
        nbundle::drawKnobReadout(g, harmonyMixSlider,    "HARM MIX", nbundle::fmtPct(harmonyMixSlider.getValue()));
        nbundle::drawKnobReadout(g, harmonySpreadSlider, "SPREAD",   nbundle::fmtPct(harmonySpreadSlider.getValue()));
        nbundle::drawKnobReadout(g, harmonyVoice1Slider, "VOICE 1",  fmtSt(harmonyVoice1Slider.getValue()));
        nbundle::drawKnobReadout(g, harmonyVoice2Slider, "VOICE 2",  fmtSt(harmonyVoice2Slider.getValue()));
    }
    else
    {
        nbundle::drawKnobReadout(g, formantSlider,  "FORMANT", fmtSt(formantSlider.getValue()));
        nbundle::drawKnobReadout(g, detuneSlider,   "DETUNE",  fmtCents(detuneSlider.getValue()));
        nbundle::drawKnobReadout(g, refPitchSlider, "A4 REF",  juce::String(refPitchSlider.getValue(), 1) + " Hz");
        nbundle::drawKnobReadout(g, mixSlider,      "MIX",     nbundle::fmtPct(mixSlider.getValue()));
        nbundle::drawKnobReadout(g, outputSlider,   "OUTPUT",  nbundle::fmtDb(outputSlider.getValue()));
    }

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

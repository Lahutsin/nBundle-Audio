#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

using namespace nbundle::theme;

namespace
{
inline juce::String fmtDeg(double deg)
{
    return juce::String(static_cast<int>(std::round(deg))) + juce::String::fromUTF8("\xc2\xb0");
}

inline juce::String fmtPan(float panPct)
{
    if (std::abs(panPct) < 1.5f) return "C";
    return (panPct < 0.0f ? "L" : "R") + juce::String(static_cast<int>(std::round(std::abs(panPct))));
}
} // namespace

//==============================================================================
// ConsoleOledDisplay — 2.5D Mix Stage | Tonal Balance | Conflicts & nPhase
//==============================================================================
NMixAudioProcessorEditor::ConsoleOledDisplay::ConsoleOledDisplay(NMixAudioProcessorEditor& ownerIn)
    : owner(ownerIn)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

juce::Rectangle<float> NMixAudioProcessorEditor::ConsoleOledDisplay::getPlotArea() const
{
    return getLocalBounds().toFloat().reduced(12.0f, 10.0f).withTrimmedTop(32.0f);
}

juce::Point<float> NMixAudioProcessorEditor::ConsoleOledDisplay::trackToStagePoint(
    float pan, float depth, float gainDb, juce::Rectangle<float> plot) const
{
    const float panNorm = std::clamp(pan / 100.0f, -1.0f, 1.0f);
    float yNorm = 0.0f;
    if (yAxisLevel)
        yNorm = 1.0f - std::clamp((gainDb + 24.0f) / 36.0f, 0.0f, 1.0f); // top = +12 dB, bottom = -24 dB
    else
        yNorm = 1.0f - std::clamp(depth / 100.0f, 0.0f, 1.0f); // bottom = FRONT (0%), top = FAR BACK (100%)

    // Subtle 2.5D perspective narrowing toward the back of the room (in DEPTH mode)
    const float persp = yAxisLevel ? 0.86f : (0.58f + 0.30f * yNorm);
    const float cx = plot.getCentreX() + panNorm * (plot.getWidth() * 0.44f * persp);
    const float cy = plot.getY() + 20.0f + yNorm * (plot.getHeight() - 52.0f);
    return { cx, cy };
}

void NMixAudioProcessorEditor::ConsoleOledDisplay::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    drawOledFrame(g, b, kGold, 8.0f);

    const auto summary = owner.processor.getHub().getMasterSummary();
    const bool isMasterMode = owner.isMasterInstance();

    // Top-left live telemetry badge inside OLED header strip
    g.setFont(makeUiFont(10.0f, true));
    g.setColour(summary.globalBypass ? kCoral : (summary.usingReference ? kCyan : kGold));
    juce::String statusBadge;
    if (summary.globalBypass)
    {
        statusBadge = "GLOBAL RAW BYPASS ACTIVE";
    }
    else if (!isMasterMode)
    {
        auto mySlot = owner.processor.getMySlot();
        const float scannedSec = mySlot ? mySlot->getScannedSeconds() : 0.0f;
        const float pkLin = mySlot ? mySlot->fullTrueMaxPeak.load(std::memory_order_relaxed) : 0.0f;
        const float pkDb = (pkLin > 1.0e-6f) ? static_cast<float>(nbundle::dsp::linToDb(pkLin)) : -60.0f;
        statusBadge = "TRACK: " + owner.processor.getCustomTrackName().toUpperCase()
                    + "  |  SCANNED: " + juce::String(scannedSec, 1) + "s"
                    + "  |  INPUT PEAK: " + (pkDb <= -59.0f ? "-inf" : (juce::String(pkDb, 1) + " dBFS"));
    }
    else
    {
        auto allTrks = owner.processor.getHub().getTrackSlotsSnapshot();
        float maxScan = 0.0f;
        int scannedCnt = 0;
        for (const auto& t : allTrks)
        {
            const float sc = t->getScannedSeconds();
            if (sc >= 0.12f) ++scannedCnt;
            if (sc > maxScan) maxScan = sc;
        }
        statusBadge = summary.targetName.toUpperCase()
                    + "  |  SCAN: " + juce::String(maxScan, 1) + "s (" + juce::String(scannedCnt) + "/" + juce::String(allTrks.size()) + ")"
                    + "  |  " + summary.statusMessage;
    }
    g.drawFittedText(statusBadge, juce::Rectangle<int>(14, 10, std::max(120, getWidth() - 620), 18),
                     juce::Justification::centredLeft, 1);

    const auto plot = getPlotArea();
    if (view == OledView::MixStage)
        paintMixStage(g, plot);
    else if (view == OledView::TonalBalance)
        paintTonalBalance(g, plot);
    else
        paintConflictsPhase(g, plot);
}

void NMixAudioProcessorEditor::ConsoleOledDisplay::paintMixStage(juce::Graphics& g, juce::Rectangle<float> plot)
{
    // 2.5D Perspective acoustic stage floor (with clean footer room for LEFT / CENTER / RIGHT)
    const auto floorPlot = plot.withTrimmedBottom(16.0f);
    const float topW = floorPlot.getWidth() * (yAxisLevel ? 0.88f : 0.58f);
    const float botW = floorPlot.getWidth() * 0.88f;
    const float cx = floorPlot.getCentreX();

    juce::Path stageFloor;
    stageFloor.startNewSubPath(cx - topW * 0.5f, floorPlot.getY() + 6.0f);
    stageFloor.lineTo(cx + topW * 0.5f, floorPlot.getY() + 6.0f);
    stageFloor.lineTo(cx + botW * 0.5f, floorPlot.getBottom() - 2.0f);
    stageFloor.lineTo(cx - botW * 0.5f, floorPlot.getBottom() - 2.0f);
    stageFloor.closeSubPath();

    g.setGradientFill(juce::ColourGradient(kCardTop.withAlpha(0.18f), cx, floorPlot.getY(),
                                           kGold.withAlpha(0.08f), cx, floorPlot.getBottom(), false));
    g.fillPath(stageFloor);
    g.setColour(kBorderLight.withAlpha(0.35f));
    g.strokePath(stageFloor, juce::PathStrokeType(1.0f));

    // Perspective stereo rays (L / L50 / C / R50 / R)
    for (float p : { -1.0f, -0.5f, 0.0f, 0.5f, 1.0f })
    {
        const float tx = cx + p * (topW * 0.5f);
        const float bx = cx + p * (botW * 0.5f);
        g.setColour((p == 0.0f ? kGold : kBorderLight).withAlpha(p == 0.0f ? 0.28f : 0.16f));
        g.drawLine(tx, floorPlot.getY() + 6.0f, bx, floorPlot.getBottom() - 2.0f, p == 0.0f ? 1.2f : 0.8f);
    }

    // Horizontal depth / level grid lines
    const char* depthLabels[4] = { "FAR", "BACK", "MID", "FRONT" };
    const char* levelLabels[4] = { "+12 dB", "0 dB", "-12 dB", "-24 dB" };
    g.setFont(makeMonoFont(8.5f, true));
    for (int i = 0; i < 4; ++i)
    {
        const float frac = static_cast<float>(i) / 3.0f;
        const float y = floorPlot.getY() + 14.0f + frac * (floorPlot.getHeight() - 28.0f);
        const float rowW = topW + frac * (botW - topW);
        g.setColour(kBorderLight.withAlpha(0.20f));
        g.drawHorizontalLine(juce::roundToInt(y), cx - rowW * 0.5f, cx + rowW * 0.5f);
        g.setColour(kTextDim.withAlpha(0.90f));
        g.drawText(yAxisLevel ? levelLabels[i] : depthLabels[i],
                   juce::roundToInt(plot.getX() + 2.0f), juce::roundToInt(y - 6.0f), 54, 12,
                   juce::Justification::centredLeft);
    }

    // L / C / R footer markers cleanly below the trapezoid
    g.setFont(makeMonoFont(8.8f, true));
    g.setColour(kTextMuted);
    const int footY = juce::roundToInt(plot.getBottom() - 12.0f);
    g.drawText("LEFT",   juce::roundToInt(cx - botW * 0.5f), footY, 46, 12, juce::Justification::centredLeft);
    g.drawText("CENTER", juce::roundToInt(cx - 28.0f),       footY, 56, 12, juce::Justification::centred);
    g.drawText("RIGHT",  juce::roundToInt(cx + botW * 0.5f - 46.0f), footY, 46, 12, juce::Justification::centredRight);

    const bool isMasterMode = owner.isMasterInstance();
    std::vector<std::shared_ptr<NMix::MixTrackSlot>> tracks;
    if (isMasterMode)
    {
        tracks = owner.processor.getHub().getTrackSlotsSnapshot();
    }
    else if (auto mySlot = owner.processor.getMySlot())
    {
        tracks.push_back(mySlot); // TRACK mode shows ONLY itself!
    }
    lastCapsules.clear();

    if (tracks.empty())
    {
        g.setFont(makeUiFont(12.5f, true));
        g.setColour(kTextMuted);
        g.drawText("Place nMix on tracks (TRACK mode) to sculpt your 2.5D Mix Stage, or use MASTER Bus finishing below.",
                   plot.toNearestInt(), juce::Justification::centred);
        return;
    }

    // Precompute capsule coordinates for conflict beams + depth-sorted painting (far -> front)
    struct DrawItem
    {
        std::shared_ptr<NMix::MixTrackSlot> slot;
        juce::Point<float> pt;
        float pan, depth, gainDb, widthPct, outDb, maskingDb;
        NMix::TrackRole role;
        juce::String name;
    };
    std::vector<DrawItem> items;
    items.reserve(tracks.size());

    for (auto& s : tracks)
    {
        DrawItem it;
        it.slot = s;
        it.pan = s->pan.load(std::memory_order_relaxed);
        it.depth = s->depth.load(std::memory_order_relaxed);
        it.gainDb = s->gainDb.load(std::memory_order_relaxed);
        it.widthPct = s->widthPct.load(std::memory_order_relaxed);
        it.outDb = s->outDb.load(std::memory_order_relaxed);
        it.maskingDb = s->maxMaskingDb.load(std::memory_order_relaxed);
        it.role = static_cast<NMix::TrackRole>(std::clamp(s->resolvedRole.load(std::memory_order_relaxed), 0, NMix::kNumTrackRoles - 1));
        {
            std::lock_guard<std::mutex> lock(s->stateMutex);
            it.name = s->trackName;
        }
        it.pt = trackToStagePoint(it.pan, it.depth, it.gainDb, plot);
        items.push_back(std::move(it));
    }

    // Separate labels of centered instruments without changing their pans
    // or depth settings. Keep an unobstructed hit area for the selection.
    std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.pt.y > b.pt.y; });
    const float gap = 37.0f;
    for (size_t i = 0; i < items.size(); ++i)
    {
        auto& item = items[i];
        const float actualY = item.pt.y;
        for (size_t j = 0; j < i; ++j)
        {
            const auto& other = items[j];
            const float clearance = 56.0f + 0.36f * (item.widthPct + other.widthPct);
            if (std::abs(item.pt.x - other.pt.x) < clearance && std::abs(item.pt.y - other.pt.y) < gap)
                item.pt.y = other.pt.y - gap;
        }
        if (item.pt.y < plot.getY() + 16.0f) item.pt.y = actualY;
    }
    std::reverse(items.begin(), items.end());
    const auto selected = std::find_if(items.begin(), items.end(), [this](const auto& item) {
        return item.slot->id == owner.selectedTargetId;
    });
    if (selected != items.end()) std::rotate(selected, selected + 1, items.end());

    // Draw live Anti-Masking conflict lines between masked tracks and higher-priority anchors
    for (const auto& it : items)
    {
        if (it.maskingDb < 0.8f) continue;
        for (const auto& hi : items)
        {
            if (hi.slot->priority.load(std::memory_order_relaxed) <= it.slot->priority.load(std::memory_order_relaxed))
                continue;
            if (hi.outDb < -45.0f) continue;
            const float alpha = std::clamp(it.maskingDb / 6.0f, 0.12f, 0.55f);
            g.setColour(kCoral.withAlpha(alpha));
            g.drawLine(it.pt.x, it.pt.y, hi.pt.x, hi.pt.y, 1.3f);
            break;
        }
    }

    // Draw each track as an illuminated stereo width capsule
    for (const auto& it : items)
    {
        const bool isSel = (it.slot->id == owner.selectedTargetId);
        const bool isMuted = it.slot->mute.load(std::memory_order_relaxed);
        const auto col = colourForRole(it.role);

        const float lvlNorm = std::clamp((it.outDb + 54.0f) / 54.0f, 0.0f, 1.0f);
        const float scale = yAxisLevel ? 1.0f : (0.76f + 0.30f * (1.0f - it.depth * 0.01f));
        const float halfW = (24.0f + (it.widthPct * 0.01f) * 34.0f) * scale;
        const float halfH = (13.0f + lvlNorm * 3.5f) * scale;
        const auto capRect = juce::Rectangle<float>(it.pt.x - halfW, it.pt.y - halfH, halfW * 2.0f, halfH * 2.0f);

        // Acoustic depth halo (reverb aura)
        const float haloExpand = 4.0f + (it.depth * 0.01f) * 14.0f + lvlNorm * 8.0f;
        g.setColour(col.withAlpha(isMuted ? 0.04f : (0.08f + lvlNorm * 0.14f)));
        g.fillRoundedRectangle(capRect.expanded(haloExpand, haloExpand * 0.65f), halfH + haloExpand * 0.65f);

        // Capsule body
        g.setGradientFill(juce::ColourGradient(col.withAlpha(isMuted ? 0.10f : (isSel ? 0.36f : 0.22f)),
                                               capRect.getX(), capRect.getY(),
                                               kBgObsidian.withAlpha(0.88f),
                                               capRect.getX(), capRect.getBottom(), false));
        g.fillRoundedRectangle(capRect, halfH);

        // Crisp rim + stereo width edge handles
        g.setColour(isMuted ? kTextDim : (isSel ? kGoldBright : col.withAlpha(0.85f)));
        g.drawRoundedRectangle(capRect, halfH, isSel ? 1.8f : 1.1f);

        if (isSel)
        {
            // Width drag pips on left & right edges
            g.setColour(kGoldBright);
            g.fillEllipse(capRect.getX() - 3.0f, it.pt.y - 3.0f, 6.0f, 6.0f);
            g.fillEllipse(capRect.getRight() - 3.0f, it.pt.y - 3.0f, 6.0f, 6.0f);
        }

        // Track name + role / phase telemetry
        g.setFont(makeUiFont(10.5f, true));
        g.setColour(isMuted ? kTextDim : kTextMain);
        g.drawFittedText(it.name, capRect.reduced(8.0f, 1.0f).toNearestInt(), juce::Justification::centred, 1);

        // Compact readout pill underneath capsule (skip non-selected sub-label if another capsule sits right below it!)
        bool occludedBelow = false;
        {
            for (const auto& other : items)
            {
                if (other.slot->id == it.slot->id) continue;
                const float dy = other.pt.y - it.pt.y;
                if (dy > 2.0f && dy < 50.0f && std::abs(other.pt.x - it.pt.x) < 148.0f)
                {
                    occludedBelow = true;
                    break;
                }
            }
        }
        if (!occludedBelow)
        {
            g.setFont(makeMonoFont(8.2f, isSel));
            g.setColour(isSel ? kGold : kTextMuted);
            const juce::String sub = juce::String(NMix::trackRoleName(it.role))
                + (yAxisLevel ? (" | " + juce::String(it.gainDb, 1) + "dB") : (" | D:" + juce::String(juce::roundToInt(it.depth)) + "%"))
                + " | W:" + juce::String(static_cast<int>(std::round(it.widthPct))) + "%"
                + (it.maskingDb > 0.4f ? (" | -" + juce::String(it.maskingDb, 1) + "dB") : "");
            g.drawText(sub, juce::roundToInt(it.pt.x - 74.0f), juce::roundToInt(capRect.getBottom() + 2.0f),
                       148, 11, juce::Justification::centred);
        }

        lastCapsules.push_back({ it.slot->id, capRect.expanded(6.0f, 4.0f), it.pt.x, it.pt.y, halfW });
    }
}

void NMixAudioProcessorEditor::ConsoleOledDisplay::paintTonalBalance(juce::Graphics& g, juce::Rectangle<float> plot)
{
    auto specArea = plot.withTrimmedRight(195.0f);
    auto rightArea = plot.removeFromRight(182.0f);

    // Log frequency grid (30 Hz..18 kHz) & dB grid (-18..+18 dB relative to 1 kHz)
    auto freqToX = [&](float hz) -> float
    {
        const float norm = (std::log2(std::clamp(hz, 25.0f, 18500.0f)) - std::log2(25.0f))
                         / (std::log2(18500.0f) - std::log2(25.0f));
        return specArea.getX() + norm * specArea.getWidth();
    };
    auto dbToY = [&](float relDb) -> float
    {
        const float norm = 1.0f - std::clamp((relDb + 18.0f) / 36.0f, 0.0f, 1.0f);
        return specArea.getY() + norm * specArea.getHeight();
    };

    g.setFont(makeMonoFont(8.0f));
    for (float f : { 30.0f, 60.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f })
    {
        const float x = freqToX(f);
        g.setColour(kBorderLight.withAlpha(0.20f));
        g.drawVerticalLine(juce::roundToInt(x), specArea.getY(), specArea.getBottom());
        g.setColour(kTextDim);
        g.drawText(f >= 1000.0f ? (juce::String(static_cast<int>(f / 1000.0f)) + "k") : juce::String(static_cast<int>(f)),
                   juce::roundToInt(x - 16.0f), juce::roundToInt(specArea.getBottom() - 12.0f), 32, 11, juce::Justification::centred);
    }
    for (float d : { 12.0f, 6.0f, 0.0f, -6.0f, -12.0f })
    {
        const float y = dbToY(d);
        g.setColour((d == 0.0f ? kGold : kBorderLight).withAlpha(d == 0.0f ? 0.25f : 0.16f));
        g.drawHorizontalLine(juce::roundToInt(y), specArea.getX(), specArea.getRight());
    }

    const auto summary = owner.processor.getHub().getMasterSummary();

    // Target Corridor Shaded Band + Exact Center Reference Curve (Genre/Sub-Genre or Multi-WAV Reference)
    juce::Path corridorTop, corridorCenter, corridorFill;
    for (int b = 0; b < NMix::kSpecBands; ++b)
    {
        const float x = freqToX(NMix::kBandCentersHz[static_cast<size_t>(b)]);
        const float half = summary.targetCorridorPerBand[static_cast<size_t>(b)];
        const float yCtr = dbToY(summary.targetCenterDb[static_cast<size_t>(b)]);
        const float yHi  = dbToY(summary.targetCenterDb[static_cast<size_t>(b)] + half);
        if (b == 0)
        {
            corridorTop.startNewSubPath(x, yHi);
            corridorCenter.startNewSubPath(x, yCtr);
            corridorFill.startNewSubPath(x, yHi);
        }
        else
        {
            corridorTop.lineTo(x, yHi);
            corridorCenter.lineTo(x, yCtr);
            corridorFill.lineTo(x, yHi);
        }
    }
    for (int b = NMix::kSpecBands - 1; b >= 0; --b)
    {
        const float x = freqToX(NMix::kBandCentersHz[static_cast<size_t>(b)]);
        const float half = summary.targetCorridorPerBand[static_cast<size_t>(b)];
        const float yLo = dbToY(summary.targetCenterDb[static_cast<size_t>(b)] - half);
        corridorFill.lineTo(x, yLo);
    }
    corridorFill.closeSubPath();

    const auto targetCol = summary.usingReference ? kCyan : kSky;
    g.setColour(targetCol.withAlpha(0.14f));
    g.fillPath(corridorFill);
    g.setColour(targetCol.withAlpha(0.40f));
    g.strokePath(corridorFill, juce::PathStrokeType(1.0f));

    // Crisp dashed center reference target line so users see exact commercial/WAV Reference АЧХ!
    juce::Path dashedCenter;
    const float dashLengths[2] = { 5.0f, 4.0f };
    juce::PathStrokeType(1.4f).createDashedStroke(dashedCenter, corridorCenter, dashLengths, 2);
    g.setColour(targetCol.withAlpha(0.88f));
    g.fillPath(dashedCenter);

    const bool isMasterMode = owner.isMasterInstance();
    auto mySlot = owner.processor.getMySlot();

    // Build displayed spectrum: in MASTER mode = Mix Sum + all track layers; in TRACK mode = ONLY this track's spectrum!
    std::array<float, NMix::kSpecBands> displaySpec {};
    if (isMasterMode)
    {
        displaySpec = summary.sumSpecDb;
    }
    else if (mySlot)
    {
        std::lock_guard<std::mutex> lock(mySlot->scanMutex);
        const auto frames = mySlot->scan.spectralFrames;
        for (int b = 0; b < NMix::kSpecBands; ++b)
        {
            if (frames >= 4)
            {
                const double p = mySlot->scan.spectrum[static_cast<size_t>(b)] / static_cast<double>(frames);
                displaySpec[static_cast<size_t>(b)] = (p > 1.0e-12) ? static_cast<float>(10.0 * std::log10(p)) : -90.0f;
            }
            else
            {
                displaySpec[static_cast<size_t>(b)] = mySlot->specDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
            }
        }
    }

    // Normalize displayed spectrum relative to 1 kHz anchor
    float anchor = 0.0f; int aCnt = 0;
    for (int b = 14; b <= 18; ++b)
        if (displaySpec[static_cast<size_t>(b)] > -80.0f) { anchor += displaySpec[static_cast<size_t>(b)]; ++aCnt; }
    if (aCnt == 0)
        for (int b = 2; b <= 27; ++b)
            if (displaySpec[b] > -70.0f) { anchor += displaySpec[b]; ++aCnt; }
    if (aCnt > 0) anchor /= static_cast<float>(aCnt);

    if (aCnt > 0)
    {
        // In MASTER mode: draw per-track role-colored spectral layers under the Mix Sum curve
        if (isMasterMode)
        {
            auto tracks = owner.processor.getHub().getTrackSlotsSnapshot();
            for (const auto& t : tracks)
            {
                if (t->mute.load(std::memory_order_relaxed)) continue;
                const auto role = static_cast<NMix::TrackRole>(std::clamp(t->resolvedRole.load(std::memory_order_relaxed), 0, NMix::kNumTrackRoles - 1));
                const auto col = colourForRole(role);
                juce::Path tPath;
                for (int b = 0; b < NMix::kSpecBands; ++b)
                {
                    const float x = freqToX(NMix::kBandCentersHz[static_cast<size_t>(b)]);
                    const float rel = t->specDb[static_cast<size_t>(b)].load(std::memory_order_relaxed) - anchor;
                    const float y = dbToY(rel);
                    if (b == 0) tPath.startNewSubPath(x, y);
                    else        tPath.lineTo(x, y);
                }
                g.setColour(col.withAlpha(t->id == owner.selectedTargetId ? 0.65f : 0.28f));
                g.strokePath(tPath, juce::PathStrokeType(t->id == owner.selectedTargetId ? 1.6f : 1.0f));
            }
        }

        juce::Path liveCurve, liveFill;
        for (int b = 0; b < NMix::kSpecBands; ++b)
        {
            const float x = freqToX(NMix::kBandCentersHz[static_cast<size_t>(b)]);
            const float rel = displaySpec[static_cast<size_t>(b)] - anchor;
            const float y = dbToY(rel);
            if (b == 0) { liveCurve.startNewSubPath(x, y); liveFill.startNewSubPath(x, specArea.getBottom()); liveFill.lineTo(x, y); }
            else        { liveCurve.lineTo(x, y); liveFill.lineTo(x, y); }
        }
        liveFill.lineTo(freqToX(NMix::kBandCentersHz.back()), specArea.getBottom());
        liveFill.closeSubPath();
        g.setGradientFill(juce::ColourGradient(kGold.withAlpha(0.20f), specArea.getX(), specArea.getY(),
                                               kGold.withAlpha(0.01f), specArea.getX(), specArea.getBottom(), false));
        g.fillPath(liveFill);
        drawGlowingPath(g, liveCurve, kGoldBright, 2.0f, 0.25f);
    }

    // Right panel: 4-Zone Pro Tonal Balance Bars + LUFS / True Peak / Correlation
    g.setColour(kCardBg.withAlpha(0.70f));
    g.fillRoundedRectangle(rightArea, 6.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(rightArea, 6.0f, 1.0f);

    const char* zNames[4] = { "LOW", "LMF", "HMF", "HIGH" };
    const float barW = 28.0f;
    const float barH = 92.0f;
    const float startX = rightArea.getX() + 14.0f;
    const float barY = rightArea.getY() + 22.0f;

    g.setFont(makeUiFont(8.5f, true));
    g.setColour(summary.usingReference ? kCyan : kTextMuted);
    g.drawText(summary.usingReference
                   ? ("REF TARGET (" + juce::String(summary.refTrackCount) + " TRK)")
                   : "4-BAND TONAL TARGET",
               rightArea.toNearestInt().removeFromTop(18), juce::Justification::centred);

    for (int z = 0; z < 4; ++z)
    {
        const float x = startX + static_cast<float>(z) * 40.0f;
        const auto well = juce::Rectangle<float>(x, barY, barW, barH);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(well, 3.0f);
        // Ideal target green corridor in middle 36%
        const auto okBand = juce::Rectangle<float>(x + 2.0f, barY + barH * 0.32f, barW - 4.0f, barH * 0.36f);
        g.setColour(kEmerald.withAlpha(0.18f));
        g.fillRoundedRectangle(okBand, 2.0f);

        const float delta = summary.zoneDeltaDb[static_cast<size_t>(z)];
        const bool inSpec = std::abs(delta) <= summary.targetCorridorDb;
        const float norm = 1.0f - std::clamp((delta + 9.0f) / 18.0f, 0.0f, 1.0f);
        const float py = barY + 4.0f + norm * (barH - 8.0f);
        g.setColour(inSpec ? kEmerald : kCoral);
        g.fillRoundedRectangle(x + 3.0f, py - 3.0f, barW - 6.0f, 6.0f, 2.0f);

        g.setFont(makeMonoFont(7.8f, true));
        g.setColour(kTextMuted);
        g.drawText(zNames[z], juce::roundToInt(x - 2.0f), juce::roundToInt(barY + barH + 2.0f), 32, 10, juce::Justification::centred);
        g.setFont(makeMonoFont(7.5f));
        g.setColour(inSpec ? kEmerald : kCoral);
        g.drawText((delta >= 0.0f ? "+" : "") + juce::String(delta, 1),
                   juce::roundToInt(x - 3.0f), juce::roundToInt(barY + barH + 12.0f), 34, 10, juce::Justification::centred);
    }

    // Loudness telemetry + Target Reference LUFS
    auto statY = juce::roundToInt(barY + barH + 26.0f);
    const auto drawStat = [&](const juce::String& lbl, const juce::String& val, juce::Colour col)
    {
        g.setFont(makeUiFont(8.5f, true));
        g.setColour(kTextMuted);
        g.drawText(lbl, juce::roundToInt(rightArea.getX() + 10.0f), statY, 72, 14, juce::Justification::centredLeft);
        g.setFont(makeMonoFont(9.5f, true));
        g.setColour(col);
        g.drawText(val, juce::roundToInt(rightArea.getX() + 80.0f), statY, 92, 14, juce::Justification::centredRight);
        statY += 16;
    };

    drawStat("LUFS-I", summary.masterLufsI <= -59.0f ? "-inf" : juce::String(summary.masterLufsI, 1) + " LUFS", kGold);
    drawStat("TGT LUFS", juce::String(summary.targetLufs, 1) + " LUFS", summary.usingReference ? kCyan : kSky);
    drawStat("TRUE PEAK", summary.masterTruePeak <= -59.0f ? "-inf" : juce::String(summary.masterTruePeak, 1) + " dBTP",
             summary.masterTruePeak > -0.3f ? kRedAlert : kEmerald);
    drawStat("CORR", (summary.masterCorr >= 0.0f ? "+" : "") + juce::String(summary.masterCorr, 2),
             summary.masterCorr < 0.0f ? kCoral : kSky);
}

void NMixAudioProcessorEditor::ConsoleOledDisplay::paintConflictsPhase(juce::Graphics& g, juce::Rectangle<float> plot)
{
    auto leftHalf = plot.withWidth(plot.getWidth() * 0.49f);
    auto rightHalf = plot.withTrimmedLeft(plot.getWidth() * 0.51f);

    const auto summary = owner.processor.getHub().getMasterSummary();
    const auto localMeters = owner.processor.getMeters();
    const bool isMasterMode = owner.isMasterInstance();
    auto mySlot = owner.processor.getMySlot();

    // Left: Inter-Track Frequency Conflict & Anti-Masking Curve (MASTER = all tracks, TRACK = self only!)
    g.setFont(makeUiFont(9.5f, true));
    g.setColour(kCoral);
    g.drawText(isMasterMode ? "MIX-WIDE MASKING & ANTI-MASKING CARVE" : "THIS TRACK ANTI-MASKING CARVE",
               leftHalf.toNearestInt().removeFromTop(16), juce::Justification::centredLeft);
    auto cPlot = leftHalf.withTrimmedTop(18.0f);
    g.setColour(kSurfaceWell.withAlpha(0.6f));
    g.fillRoundedRectangle(cPlot, 5.0f);

    juce::Path maskPath, maskFill;
    for (int b = 0; b < NMix::kSpecBands; ++b)
    {
        const float x = cPlot.getX() + (static_cast<float>(b) / static_cast<float>(NMix::kSpecBands - 1)) * cPlot.getWidth();
        const float cutDb = isMasterMode
            ? summary.totalConflictDb[static_cast<size_t>(b)]
            : (mySlot ? mySlot->maskingDb[static_cast<size_t>(b)].load(std::memory_order_relaxed) : 0.0f);
        const float y = cPlot.getY() + 10.0f + std::clamp(cutDb / 9.0f, 0.0f, 1.0f) * (cPlot.getHeight() - 24.0f);
        if (b == 0) { maskPath.startNewSubPath(x, y); maskFill.startNewSubPath(x, cPlot.getY() + 10.0f); maskFill.lineTo(x, y); }
        else        { maskPath.lineTo(x, y); maskFill.lineTo(x, y); }
    }
    maskFill.lineTo(cPlot.getRight(), cPlot.getY() + 10.0f);
    maskFill.closeSubPath();
    g.setColour(kCoral.withAlpha(0.22f));
    g.fillPath(maskFill);
    drawGlowingPath(g, maskPath, kCoral, 2.0f, 0.28f);

    g.setFont(makeMonoFont(8.5f));
    g.setColour(kTextDim);
    g.drawText("0 dB", juce::roundToInt(cPlot.getX() + 6.0f), juce::roundToInt(cPlot.getY() + 4.0f), 40, 12, juce::Justification::centredLeft);
    g.drawText("-9 dB CARVE", juce::roundToInt(cPlot.getX() + 6.0f), juce::roundToInt(cPlot.getBottom() - 16.0f), 80, 12, juce::Justification::centredLeft);

    // Right: Analytical nPhase Before vs After Linearization Graph
    const auto& pt = localMeters.phase;
    const bool linOn = summary.phaseLinearGlobal;
    g.setFont(makeUiFont(9.5f, true));
    g.setColour(kEmerald);
    const juce::String pHead = "ANALYTICAL nPHASE: " + juce::String(pt.rmsBeforeDeg, 1)
        + juce::String::fromUTF8("\xc2\xb0 -> ") + juce::String(linOn ? pt.rmsAfterDeg : pt.rmsBeforeDeg, 1)
        + juce::String::fromUTF8("\xc2\xb0");
    g.drawText(pHead, rightHalf.toNearestInt().removeFromTop(16), juce::Justification::centredLeft);

    auto pPlot = rightHalf.withTrimmedTop(18.0f);
    g.setColour(kSurfaceWell.withAlpha(0.6f));
    g.fillRoundedRectangle(pPlot, 5.0f);

    // Zero-degree phase center line
    g.setColour(kBorderLight.withAlpha(0.45f));
    g.drawHorizontalLine(juce::roundToInt(pPlot.getCentreY()), pPlot.getX(), pPlot.getRight());

    juce::Path beforePath, afterPath;
    constexpr int N = NMix::PhaseTelemetry::kPlotPoints;
    for (int i = 0; i < N; ++i)
    {
        const float x = pPlot.getX() + (static_cast<float>(i) / static_cast<float>(N - 1)) * pPlot.getWidth();
        const float yB = pPlot.getCentreY() - (pt.phaseBeforeDeg[static_cast<size_t>(i)] / 180.0f) * (pPlot.getHeight() * 0.45f);
        const float yA = pPlot.getCentreY() - ((linOn ? pt.phaseAfterDeg[static_cast<size_t>(i)] : pt.phaseBeforeDeg[static_cast<size_t>(i)]) / 180.0f) * (pPlot.getHeight() * 0.45f);
        if (i == 0) { beforePath.startNewSubPath(x, yB); afterPath.startNewSubPath(x, yA); }
        else        { beforePath.lineTo(x, yB); afterPath.lineTo(x, yA); }
    }

    g.setColour(kAmber.withAlpha(0.60f));
    g.strokePath(beforePath, juce::PathStrokeType(1.4f));
    drawGlowingPath(g, afterPath, linOn ? kEmerald : kAmber, 2.0f, 0.28f);

    g.setFont(makeMonoFont(8.5f));
    g.setColour(kTextDim);
    g.drawText("+180" + juce::String::fromUTF8("\xc2\xb0"), juce::roundToInt(pPlot.getX() + 6.0f), juce::roundToInt(pPlot.getY() + 4.0f), 42, 12, juce::Justification::centredLeft);
    g.drawText("-180" + juce::String::fromUTF8("\xc2\xb0"), juce::roundToInt(pPlot.getX() + 6.0f), juce::roundToInt(pPlot.getBottom() - 16.0f), 42, 12, juce::Justification::centredLeft);
}

void NMixAudioProcessorEditor::ConsoleOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    if (view != OledView::MixStage)
        return;

    dragTrackId = 0;
    draggingWidth = false;

    for (auto it = lastCapsules.rbegin(); it != lastCapsules.rend(); ++it)
    {
        if (it->bounds.contains(e.position))
        {
            dragTrackId = it->trackId;
            dragEdgeSign = e.position.x < it->cx ? -1.0f : 1.0f;
            owner.selectTrackOrMaster(dragTrackId);
            NMix::TrackControlState original;
            if (owner.getSelectedTrackState(original))
                dragOffset = trackToStagePoint(original.pan, original.depth, original.gainDb, getPlotArea()) - e.position;

            // Detect edge grab for Stereo Width drag!
            if (std::abs(std::abs(e.position.x - it->cx) - it->halfW) < 10.0f)
            {
                draggingWidth = true;
                NMix::TrackControlState st {};
                if (owner.getSelectedTrackState(st))
                    dragStartWidth = st.widthPct;
                dragStartX = e.position.x;
            }
            if (owner.isEditingOwnTrack())
            {
                if (auto* p = owner.processor.getState().getParameter(NMix::params::kPan)) p->beginChangeGesture();
                if (auto* p = owner.processor.getState().getParameter(yAxisLevel ? NMix::params::kGainDb : NMix::params::kDepth)) p->beginChangeGesture();
                if (draggingWidth)
                    if (auto* p = owner.processor.getState().getParameter(NMix::params::kWidthPct)) p->beginChangeGesture();
            }
            return;
        }
    }
}

void NMixAudioProcessorEditor::ConsoleOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (view != OledView::MixStage || dragTrackId == 0)
        return;

    NMix::TrackControlState st {};
    if (!owner.getSelectedTrackState(st))
        return;

    const auto plot = getPlotArea();
    if (draggingWidth)
    {
        const float dx = e.position.x - dragStartX;
        st.widthPct = std::clamp(dragStartWidth + dragEdgeSign * dx * 1.4f, 0.0f, 200.0f);
    }
    else
    {
        const auto target = e.position + dragOffset;
        const float yNorm = std::clamp((target.y - (plot.getY() + 20.0f)) / std::max(10.0f, plot.getHeight() - 52.0f), 0.0f, 1.0f);
        const float persp = yAxisLevel ? 0.86f : (0.58f + 0.30f * yNorm);
        const float panNorm = std::clamp((target.x - plot.getCentreX()) / std::max(10.0f, plot.getWidth() * 0.44f * persp), -1.0f, 1.0f);
        st.pan = std::round(panNorm * 200.0f) * 0.5f;
        if (yAxisLevel)
            st.gainDb = std::clamp((1.0f - yNorm) * 36.0f - 24.0f, -24.0f, 12.0f);
        else
            st.depth = std::clamp((1.0f - yNorm) * 100.0f, 0.0f, 100.0f);
    }

    owner.commitSelectedTrackState(st);
    owner.syncDeckFromSelectedTarget();
    repaint();
}

void NMixAudioProcessorEditor::ConsoleOledDisplay::mouseUp(const juce::MouseEvent&)
{
    if (dragTrackId != 0 && owner.isEditingOwnTrack())
    {
        if (auto* p = owner.processor.getState().getParameter(NMix::params::kPan)) p->endChangeGesture();
        if (auto* p = owner.processor.getState().getParameter(yAxisLevel ? NMix::params::kGainDb : NMix::params::kDepth)) p->endChangeGesture();
        if (draggingWidth)
            if (auto* p = owner.processor.getState().getParameter(NMix::params::kWidthPct)) p->endChangeGesture();
    }
    dragTrackId = 0;
    draggingWidth = false;
}

void NMixAudioProcessorEditor::ConsoleOledDisplay::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (view != OledView::MixStage)
        return;
    for (auto it = lastCapsules.rbegin(); it != lastCapsules.rend(); ++it)
    {
        if (it->bounds.contains(e.position))
        {
            owner.selectTrackOrMaster(it->trackId);
            NMix::TrackControlState st {};
            if (owner.getSelectedTrackState(st))
            {
                st.widthPct = std::clamp(st.widthPct + wheel.deltaY * 60.0f, 0.0f, 200.0f);
                owner.commitSelectedTrackState(st);
                owner.syncDeckFromSelectedTarget();
                repaint();
            }
            return;
        }
    }
}

//==============================================================================
// TrackRosterView — Master Bus + All Connected Tracks
//==============================================================================
void NMixAudioProcessorEditor::TrackRosterView::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds();
    int y = 2;
    const bool isMasterMode = owner.isMasterInstance();

    if (!isMasterMode)
    {
        // TRACK mode: show ONLY THIS TRACK's focused inspector (no other tracks!)
        auto s = owner.processor.getMySlot();
        if (!s) return;
        const bool solo = s->solo.load(std::memory_order_relaxed);
        const bool mute = s->mute.load(std::memory_order_relaxed);
        const auto role = static_cast<NMix::TrackRole>(std::clamp(s->resolvedRole.load(std::memory_order_relaxed), 0, NMix::kNumTrackRoles - 1));
        const auto col = colourForRole(role);

        juce::String tname;
        {
            std::lock_guard<std::mutex> lock(s->stateMutex);
            tname = s->trackName;
        }

        const auto hdr = juce::Rectangle<int>(2, y, b.getWidth() - 4, 34).toFloat();
        g.setColour(col.withAlpha(0.20f));
        g.fillRoundedRectangle(hdr, 5.0f);
        g.setColour(col);
        g.drawRoundedRectangle(hdr, 5.0f, 1.2f);
        g.setColour(col);
        g.fillEllipse(hdr.getX() + 8.0f, hdr.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setFont(makeUiFont(11.0f, true));
        g.setColour(kTextMain);
        g.drawFittedText(tname, hdr.toNearestInt().withTrimmedLeft(22).withTrimmedRight(48), juce::Justification::centredLeft, 1);

        const auto sRect = juce::Rectangle<float>(hdr.getRight() - 44.0f, hdr.getY() + 6.0f, 19.0f, hdr.getHeight() - 12.0f);
        const auto mRect = juce::Rectangle<float>(hdr.getRight() - 22.0f, hdr.getY() + 6.0f, 19.0f, hdr.getHeight() - 12.0f);
        g.setColour(solo ? kGold : kSurfaceWell);
        g.fillRoundedRectangle(sRect, 3.0f);
        g.setFont(makeUiFont(8.5f, true));
        g.setColour(solo ? kBgObsidian : kTextMuted);
        g.drawText("S", sRect.toNearestInt(), juce::Justification::centred);
        g.setColour(mute ? kCoral : kSurfaceWell);
        g.fillRoundedRectangle(mRect, 3.0f);
        g.setColour(mute ? kBgObsidian : kTextMuted);
        g.drawText("M", mRect.toNearestInt(), juce::Justification::centred);

        int sy = 46;
        auto drawRow = [&](const juce::String& lbl, const juce::String& val, juce::Colour vc)
        {
            g.setFont(makeUiFont(8.8f, true));
            g.setColour(kTextMuted);
            g.drawText(lbl, 6, sy, 86, 16, juce::Justification::centredLeft);
            g.setFont(makeMonoFont(9.5f, true));
            g.setColour(vc);
            g.drawText(val, 88, sy, b.getWidth() - 94, 16, juce::Justification::centredRight);
            sy += 21;
        };

        const float scSec = s->getScannedSeconds();
        const float maxPkLin = s->fullTrueMaxPeak.load(std::memory_order_relaxed);
        const float maxPkDb = (maxPkLin > 1.0e-6f) ? static_cast<float>(nbundle::dsp::linToDb(maxPkLin)) : -60.0f;
        const float rmsNow = s->rmsDb.load(std::memory_order_relaxed);
        const float maskNow = s->maxMaskingDb.load(std::memory_order_relaxed);

        drawRow("ROLE", NMix::trackRoleName(role), col);
        drawRow("FULL SCAN", juce::String(scSec, 1) + " sec", scSec > 1.0f ? kEmerald : kTextMuted);
        drawRow("LIVE RMS", rmsNow <= -59.0f ? "-inf" : (juce::String(rmsNow, 1) + " dBFS"), kTextMain);
        drawRow("INPUT PEAK", maxPkDb <= -59.0f ? "-inf" : (juce::String(maxPkDb, 1) + " dBFS"), maxPkDb > -1.0f ? kAmber : kEmerald);
        drawRow("CEILING", s->power.load() && !owner.processor.getHub().isGlobalBypass() ? "-0.3 dBFS" : "BYPASS", kEmerald);
        drawRow("UNMASK", maskNow > 0.1f ? ("-" + juce::String(maskNow, 1) + " dB") : "CLEAR", maskNow > 0.5f ? kCoral : kSky);
        drawRow("PHASE", juce::String(s->phaseBeforeDeg.load(std::memory_order_relaxed), 1)
                         + juce::String::fromUTF8("\xc2\xb0->")
                         + juce::String(s->phaseAfterDeg.load(std::memory_order_relaxed), 1)
                         + juce::String::fromUTF8("\xc2\xb0"), kGold);
        return;
    }

    // MASTER mode: Row 0 = MASTER BUS + ALL connected tracks
    {
        const bool sel = (owner.selectedTargetId == 0);
        const auto r = juce::Rectangle<int>(2, y, b.getWidth() - 4, rowH - 2).toFloat();
        g.setColour(sel ? kGold.withAlpha(0.22f) : kSurfaceWell);
        g.fillRoundedRectangle(r, 4.5f);
        g.setColour(sel ? kGold : kCardBorder);
        g.drawRoundedRectangle(r, 4.5f, 1.0f);

        g.setColour(kGold);
        g.fillEllipse(r.getX() + 7.0f, r.getCentreY() - 3.5f, 7.0f, 7.0f);
        g.setFont(makeUiFont(10.5f, true));
        g.setColour(sel ? kGoldBright : kTextMain);
        g.drawText("MASTER BUS", r.toNearestInt().withTrimmedLeft(20).withTrimmedRight(56), juce::Justification::centredLeft);

        const auto sum = owner.processor.getHub().getMasterSummary();
        g.setFont(makeMonoFont(9.0f, true));
        g.setColour(kGold);
        g.drawText(sum.masterLufsI <= -59.0f ? "BUS" : (juce::String(sum.masterLufsI, 1) + " LU"),
                   r.toNearestInt().withTrimmedRight(6), juce::Justification::centredRight);
        y += rowH + 2;
    }

    auto tracks = owner.processor.getHub().getTrackSlotsSnapshot();
    for (int index = firstRow(); index < static_cast<int>(tracks.size()); ++index)
    {
        if (y + rowH > b.getHeight()) break;
        const auto& s = tracks[static_cast<size_t>(index)];
        const bool sel = (owner.selectedTargetId == s->id);
        const bool solo = s->solo.load(std::memory_order_relaxed);
        const bool mute = s->mute.load(std::memory_order_relaxed);
        const auto role = static_cast<NMix::TrackRole>(std::clamp(s->resolvedRole.load(std::memory_order_relaxed), 0, NMix::kNumTrackRoles - 1));
        const auto col = colourForRole(role);

        juce::String tname;
        {
            std::lock_guard<std::mutex> lock(s->stateMutex);
            tname = s->trackName;
        }

        const auto r = juce::Rectangle<int>(2, y, rowWidth() - 4, rowH - 2).toFloat();
        g.setColour(sel ? col.withAlpha(0.20f) : kCtrlBg.withAlpha(0.75f));
        g.fillRoundedRectangle(r, 4.0f);
        g.setColour(sel ? col : kCardBorder);
        g.drawRoundedRectangle(r, 4.0f, sel ? 1.2f : 0.8f);

        // Role colour dot
        g.setColour(col);
        g.fillEllipse(r.getX() + 7.0f, r.getCentreY() - 3.5f, 7.0f, 7.0f);

        // Mini live level bar along bottom edge
        const float lvlNorm = std::clamp((s->outDb.load(std::memory_order_relaxed) + 54.0f) / 54.0f, 0.0f, 1.0f);
        g.setColour(col.withAlpha(0.55f));
        g.fillRoundedRectangle(r.getX() + 4.0f, r.getBottom() - 2.5f, (r.getWidth() - 8.0f) * lvlNorm, 2.0f, 1.0f);

        // Track name
        g.setFont(makeUiFont(10.0f, sel));
        g.setColour(mute ? kTextDim : kTextMain);
        g.drawFittedText(tname, r.toNearestInt().withTrimmedLeft(19).withTrimmedRight(96), juce::Justification::centredLeft, 1);
        g.setFont(makeMonoFont(9.0f, true));
        g.setColour(s->power.load() ? kTextMuted : kAmber);
        g.drawText(s->power.load() ? juce::String(s->gainDb.load(), 1) + " dB" : juce::String("OFF"),
                   r.toNearestInt().withTrimmedRight(46).removeFromRight(50), juce::Justification::centredRight);

        // S / M mini buttons
        const auto sRect = juce::Rectangle<float>(r.getRight() - 42.0f, r.getY() + 4.0f, 18.0f, r.getHeight() - 8.0f);
        const auto mRect = juce::Rectangle<float>(r.getRight() - 22.0f, r.getY() + 4.0f, 18.0f, r.getHeight() - 8.0f);

        g.setColour(solo ? kGold : kSurfaceWell);
        g.fillRoundedRectangle(sRect, 3.0f);
        g.setFont(makeUiFont(8.5f, true));
        g.setColour(solo ? kBgObsidian : kTextMuted);
        g.drawText("S", sRect.toNearestInt(), juce::Justification::centred);

        g.setColour(mute ? kCoral : kSurfaceWell);
        g.fillRoundedRectangle(mRect, 3.0f);
        g.setColour(mute ? kBgObsidian : kTextMuted);
        g.drawText("M", mRect.toNearestInt(), juce::Justification::centred);

        y += rowH;
    }
}

void NMixAudioProcessorEditor::TrackRosterView::updateRange(int count, int selectedRow)
{
    const int rows = visibleRows();
    scroll.setBounds(getWidth() - 10, top, 10, rows * rowH);
    scroll.setRangeLimits(0, std::max(rows, count), juce::dontSendNotification);
    double start = scroll.getCurrentRangeStart();
    if (selectedRow >= 0)
        start = std::clamp(start, double(selectedRow - rows + 1), double(selectedRow));
    scroll.setCurrentRange(start, rows, juce::dontSendNotification);
    scroll.setVisible(count > rows);
}

void NMixAudioProcessorEditor::TrackRosterView::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (!scroll.isVisible()) return;
    const float delta = wheel.deltaY * (wheel.isSmooth ? 5.0f : 10.0f);
    scroll.setCurrentRangeStart(scroll.getCurrentRangeStart() - delta);
    repaint();
}

void NMixAudioProcessorEditor::TrackRosterView::mouseDown(const juce::MouseEvent& e)
{
    if (!owner.isMasterInstance())
    {
        // TRACK mode: only S / M buttons on own track header
        auto mySlot = owner.processor.getMySlot();
        if (!mySlot || e.y > 38) return;
        const int w = getWidth();
        if (e.x >= w - 46 && e.x < w - 24)
        {
            NMix::TrackControlState st {};
            if (owner.getSelectedTrackState(st)) { st.solo = !st.solo; owner.commitSelectedTrackState(st); repaint(); }
        }
        else if (e.x >= w - 24)
        {
            NMix::TrackControlState st {};
            if (owner.getSelectedTrackState(st)) { st.mute = !st.mute; owner.commitSelectedTrackState(st); repaint(); }
        }
        return;
    }

    if (e.y < rowH + 4)
    {
        owner.selectTrackOrMaster(0);
        return;
    }

    auto tracks = owner.processor.getHub().getTrackSlotsSnapshot();
    if (e.y >= top + visibleRows() * rowH) return;
    const int idx = firstRow() + (e.y - top) / rowH;
    if (idx < 0 || idx >= static_cast<int>(tracks.size()))
        return;

    auto& slot = tracks[static_cast<size_t>(idx)];
    const int w = rowWidth();

    // Check S / M pills
    if (e.x >= w - 44 && e.x < w - 24)
    {
        NMix::TrackControlState st {};
        if (owner.processor.getHub().getTrackControlState(slot->id, st))
        {
            st.solo = !st.solo;
            owner.processor.getHub().sendTrackCommand(slot->id, st);
            repaint();
        }
        return;
    }
    if (e.x >= w - 24)
    {
        NMix::TrackControlState st {};
        if (owner.processor.getHub().getTrackControlState(slot->id, st))
        {
            st.mute = !st.mute;
            owner.processor.getHub().sendTrackCommand(slot->id, st);
            repaint();
        }
        return;
    }

    owner.selectTrackOrMaster(slot->id);
}

//==============================================================================
// NMixAudioProcessorEditor
//==============================================================================
juce::Colour NMixAudioProcessorEditor::colourForRole(NMix::TrackRole r) noexcept
{
    switch (r)
    {
        case NMix::TrackRole::Kick:    return kCoral;
        case NMix::TrackRole::Bass:    return kAmber;
        case NMix::TrackRole::Snare:   return kSky;
        case NMix::TrackRole::Drums:   return kCyan;
        case NMix::TrackRole::Vocal:   return kGold;
        case NMix::TrackRole::BackVox: return kGoldBright;
        case NMix::TrackRole::Guitar:  return kEmerald;
        case NMix::TrackRole::Keys:    return kSky.brighter(0.2f);
        case NMix::TrackRole::Pads:    return kModAccent;
        case NMix::TrackRole::Fx:      return kModAccent.brighter(0.2f);
        default:                       return kTextMain;
    }
}

NMixAudioProcessorEditor::NMixAudioProcessorEditor(NMixAudioProcessor& proc)
    : AudioProcessorEditor(&proc),
      processor(proc),
      oled(*this),
      roster(*this)
{
    setLookAndFeel(&lnf);

    // Top console bar
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    powerBtn.setToggleState(nbundle::dsp::loadBool(processor.getState(), NMix::params::kPower, true), juce::dontSendNotification);
    powerBtn.setTooltip("Enable or bypass this nMix instance");
    powerBtn.onClick = [this]
    {
        nbundle::dsp::setParamPlain(processor.getState(), NMix::params::kPower, powerBtn.getToggleState() ? 1.0f : 0.0f);
        processor.pushLocalApvtsToSlot();
    };
    addAndMakeVisible(powerBtn);

    roleTrackBtn.setClickingTogglesState(false);
    roleTrackBtn.getProperties().set("accent", "4ea8e8");
    roleTrackBtn.setTooltip("Set this instance as a TRACK satellite (controlled from MASTER console)");
    roleTrackBtn.onClick = [this]
    {
        nbundle::dsp::setParamPlain(processor.getState(), NMix::params::kInstanceRole, 0.0f);
        processor.pushLocalApvtsToSlot();
        selectedTargetId = processor.getMyTrackId();
        updateRoleVisibility();
        syncDeckFromSelectedTarget();
        repaint();
    };
    addAndMakeVisible(roleTrackBtn);

    roleMasterBtn.setClickingTogglesState(false);
    roleMasterBtn.getProperties().set("accent", "eab354");
    roleMasterBtn.getProperties().set("solidOn", true);
    roleMasterBtn.setTooltip("Set this instance as the MASTER AI Mix Console & Finishing Bus");
    roleMasterBtn.onClick = [this]
    {
        nbundle::dsp::setParamPlain(processor.getState(), NMix::params::kInstanceRole, 1.0f);
        processor.pushLocalApvtsToSlot();
        selectedTargetId = 0;
        updateRoleVisibility();
        syncDeckFromSelectedTarget();
        repaint();
    };
    addAndMakeVisible(roleMasterBtn);

    prevPresetBtn.setTooltip("Previous preset");
    prevPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(-1); };
    addAndMakeVisible(prevPresetBtn);

    nextPresetBtn.setTooltip("Next preset");
    nextPresetBtn.onClick = [this] { if (presetBrowser) presetBrowser->step(1); };
    addAndMakeVisible(nextPresetBtn);

    presetDisplay.onClick = [this] { if (presetBrowser) presetBrowser->open(); };
    addAndMakeVisible(presetDisplay);

    savePresetBtn.setTooltip("Save current settings as a User XML preset");
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    undoBtn.setTooltip("Undo last parameter change");
    undoBtn.onClick = [this] { processor.getUndoManager().undo(); processor.pushLocalApvtsToSlot(); syncDeckFromSelectedTarget(); };
    addAndMakeVisible(undoBtn);

    redoBtn.setTooltip("Redo last undone parameter change");
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); processor.pushLocalApvtsToSlot(); syncDeckFromSelectedTarget(); };
    addAndMakeVisible(redoBtn);

    // Populate grouped 24-genre & sub-genre dropdown (preserves exact enum ID + 1!)
    {
        struct GenreGroup { const char* title; std::initializer_list<NMix::GenreId> items; };
        const GenreGroup groups[] = {
            { "POP & VOCAL",            { NMix::GenreId::ModernPop, NMix::GenreId::Synthwave, NMix::GenreId::Hyperpop, NMix::GenreId::KPopDance } },
            { "HIP-HOP, R&B & URBAN",   { NMix::GenreId::HipHopTrap, NMix::GenreId::BoomBap, NMix::GenreId::UkDrill, NMix::GenreId::RnbNeoSoul, NMix::GenreId::ReggaetonAfro } },
            { "ELECTRONIC / EDM",       { NMix::GenreId::EdmClub, NMix::GenreId::TechHouse, NMix::GenreId::TechnoPeak, NMix::GenreId::DrumAndBass, NMix::GenreId::DubstepBass, NMix::GenreId::TranceProg } },
            { "ROCK & METAL",           { NMix::GenreId::RockLive, NMix::GenreId::IndieAltRock, NMix::GenreId::MetalTight, NMix::GenreId::MetalDjent } },
            { "GROOVE, JAZZ & ACOUSTIC",{ NMix::GenreId::FunkDisco, NMix::GenreId::AcousticJazz, NMix::GenreId::AcousticFolk } },
            { "LO-FI & CINEMATIC",      { NMix::GenreId::LoFiIndie, NMix::GenreId::Cinematic } }
        };
        for (const auto& grp : groups)
        {
            genreBox.addSectionHeading(grp.title);
            for (const auto gid : grp.items)
                genreBox.addItem(NMix::genreName(gid), static_cast<int>(gid) + 1);
        }
    }
    genreBox.setSelectedId(static_cast<int>(processor.getHub().getGlobalGenre()) + 1, juce::dontSendNotification);
    genreBox.setTooltip("Select from 24 genres & sub-genres (reference-calibrated 32-band tonal curve & 2.5D mix stage)");
    genreBox.onChange = [this]
    {
        const int gIdx = std::max(0, genreBox.getSelectedId() - 1);
        nbundle::dsp::setParamPlain(processor.getState(), NMix::params::kGenre, static_cast<float>(gIdx));
        processor.getHub().setGlobalGenre(static_cast<NMix::GenreId>(gIdx));
        processor.getHub().clearReference();
        updateRoleVisibility();
        oled.repaint();
    };
    addAndMakeVisible(genreBox);

    loadRefBtn.getProperties().set("accent", "42b8d4");
    loadRefBtn.setTooltip("Load 1 or multiple reference WAV/AIFF/FLAC/MP3 tracks to build an averaged Reference Tonal Balance curve");
    loadRefBtn.onClick = [this] { loadReferenceDialog(); };
    addAndMakeVisible(loadRefBtn);

    autoMixBtn.getProperties().set("accent", "eab354");
    autoMixBtn.getProperties().set("solidOn", true);
    autoMixBtn.setToggleState(true, juce::dontSendNotification);
    autoMixBtn.setTooltip("Play the song first. Balance scanned tracks by role, section and target. Muted and powered-off tracks are skipped.");
    autoMixBtn.onClick = [this]
    {
        const auto g = processor.getHub().getGlobalGenre();
        processor.getHub().runAutoMix(g, true, true, &processor.getUndoManager());
        syncDeckFromSelectedTarget();
        oled.repaint();
        roster.repaint();
    };
    addAndMakeVisible(autoMixBtn);

    globalRawBtn.getProperties().set("accent", "e87b4a");
    globalRawBtn.setTooltip("Global A/B: bypass ALL nMix tracks and Master simultaneously to compare Raw Mix vs nMix");
    globalRawBtn.onClick = [this]
    {
        const bool next = !processor.getHub().isGlobalBypass();
        processor.getHub().setGlobalBypass(next);
        globalRawBtn.setToggleState(next, juce::dontSendNotification);
        oled.repaint();
    };
    addAndMakeVisible(globalRawBtn);

    phaseLinBtn.getProperties().set("accent", "42c288");
    phaseLinBtn.setToggleState(processor.getHub().isGlobalPhaseLinear(), juce::dontSendNotification);
    phaseLinBtn.setTooltip("Enable phase correction (512 samples). MASTER gates phase correction for the entire session.");
    phaseLinBtn.onClick = [this]
    {
        const bool next = !phaseLinBtn.getToggleState();
        if (isMasterInstance()) processor.getHub().setGlobalPhaseLinear(next);
        nbundle::dsp::setParamPlain(processor.getState(), NMix::params::kPhaseLinearMode, next ? 1.0f : 0.0f);
        phaseLinBtn.setToggleState(next, juce::dontSendNotification);
        oled.repaint();
    };
    addAndMakeVisible(phaseLinBtn);

    scaleBtn.setTooltip("Change UI scale (75% - 150%)");
    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % static_cast<int>(kScales.size())); };
    addAndMakeVisible(scaleBtn);

    // OLED & sub-buttons
    addAndMakeVisible(oled);

    auto setupViewBtn = [&](juce::TextButton& b, OledView v, const juce::String& tip)
    {
        b.getProperties().set("accent", "eab354");
        b.setTooltip(tip);
        b.onClick = [this, v]
        {
            oled.setView(v);
            viewStageBtn.setToggleState(v == OledView::MixStage, juce::dontSendNotification);
            viewTonalBtn.setToggleState(v == OledView::TonalBalance, juce::dontSendNotification);
            viewPhaseBtn.setToggleState(v == OledView::ConflictsPhase, juce::dontSendNotification);
            updateRoleVisibility();
        };
        addAndMakeVisible(b);
    };
    setupViewBtn(viewStageBtn, OledView::MixStage, "Interactive 2.5D acoustic mix stage (drag pan, depth/level, stereo width)");
    setupViewBtn(viewTonalBtn, OledView::TonalBalance, "Genre & Reference 32-band Tonal Balance corridor + LUFS/TP meters");
    setupViewBtn(viewPhaseBtn, OledView::ConflictsPhase, "Inter-track Anti-Masking conflict curve + analytical nPhase linearization");
    viewStageBtn.setToggleState(true, juce::dontSendNotification);

    yAxisBtn.getProperties().set("accent", "4ea8e8");
    yAxisBtn.setTooltip("Switch vertical axis of Mix Stage between Acoustic Depth (Front/Back) and Track Gain");
    yAxisBtn.onClick = [this]
    {
        const bool next = !oled.isYAxisLevel();
        oled.setYAxisLevel(next);
        yAxisBtn.setButtonText(next ? "Y: LEVEL" : "Y: DEPTH");
    };
    addAndMakeVisible(yAxisBtn);

    applyStageBtn.getProperties().set("accent", "eab354");
    applyStageBtn.setTooltip("Arrange all connected tracks to the selected genre's classic 2.5D mix stage");
    applyStageBtn.onClick = [this]
    {
        processor.getHub().applyGenreStageToAllTracks(processor.getHub().getGlobalGenre());
        syncDeckFromSelectedTarget();
        oled.repaint();
        roster.repaint();
    };
    addAndMakeVisible(applyStageBtn);

    autoAlignBtn.getProperties().set("accent", "42c288");
    autoAlignBtn.setTooltip("Run GCC-PHAT phase & time alignment across connected tracks (uses full-song peak burst)");
    autoAlignBtn.onClick = [this]
    {
        processor.getHub().runAutoAlignAllTracks();
        syncDeckFromSelectedTarget();
        oled.repaint();
    };
    addAndMakeVisible(autoAlignBtn);

    resetScanBtn.getProperties().set("accent", "42b8d4");
    resetScanBtn.setTooltip("Reset whole-song full-track analysis counters before playing the entire song");
    resetScanBtn.onClick = [this]
    {
        processor.getHub().resetAllFullTrackScans();
        processor.getDsp().resetMasterLoudness();
        oled.repaint();
        roster.repaint();
    };
    addAndMakeVisible(resetScanBtn);

    clearRefBtn.getProperties().set("accent", "e87b4a");
    clearRefBtn.setTooltip("Clear loaded WAV reference curve and return to active Genre/Sub-Genre curve");
    clearRefBtn.onClick = [this]
    {
        processor.getHub().clearReference();
        updateRoleVisibility();
        oled.repaint();
    };
    addAndMakeVisible(clearRefBtn);

    addAndMakeVisible(roster);
    addAndMakeVisible(meterBridge);

    // Bottom Modular Rack Controls
    const char* tabNames[7] = { "STAGE", "ALIGN", "EQ + SCULPT", "DYNAMICS", "EXCITER", "WIDTH", "SPACE" };
    for (int i = 0; i < 7; ++i)
    {
        moduleTabs[static_cast<size_t>(i)].setButtonText(tabNames[i]);
        moduleTabs[static_cast<size_t>(i)].getProperties().set("accent", "eab354");
        moduleTabs[static_cast<size_t>(i)].onClick = [this, i] { selectModuleTab(static_cast<ModuleTab>(i)); };
        addAndMakeVisible(moduleTabs[static_cast<size_t>(i)]);
    }

    modulePowerBtn.getProperties().set("accent", "42c288");
    modulePowerBtn.setTooltip("Enable or bypass the currently selected processing module");
    modulePowerBtn.onClick = [this] { toggleActiveModulePower(); };
    addAndMakeVisible(modulePowerBtn);

    for (int i = 0; i < NMix::kNumTrackRoles; ++i)
        targetRoleBox.addItem(NMix::trackRoleName(static_cast<NMix::TrackRole>(i)), i + 1);
    targetRoleBox.setTooltip("Assign instrument role (controls Anti-Masking priority & Genre Stage placement)");
    targetRoleBox.onChange = [this]
    {
        if (syncingDeck || selectedTargetId == 0) return;
        NMix::TrackControlState st {};
        if (getSelectedTrackState(st))
        {
            st.trackRole = std::max(0, targetRoleBox.getSelectedId() - 1);
            commitSelectedTrackState(st);
            oled.repaint();
            roster.repaint();
        }
    };
    addAndMakeVisible(targetRoleBox);

    deckChoiceBox.onChange = [this]
    {
        if (!syncingDeck)
            applyDeckChoiceChange(std::max(0, deckChoiceBox.getSelectedId() - 1));
    };
    addAndMakeVisible(deckChoiceBox);

    deckToggleBtn.getProperties().set("accent", "e87b4a");
    deckToggleBtn.onClick = [this]
    {
        if (syncingDeck || selectedTargetId == 0) return;
        NMix::TrackControlState st {};
        if (getSelectedTrackState(st))
        {
            st.alignInvert = deckToggleBtn.getToggleState();
            commitSelectedTrackState(st);
        }
    };
    addAndMakeVisible(deckToggleBtn);

    for (int i = 0; i < kMaxDeckKnobs; ++i)
    {
        nbundle::configureRotary(deckKnobs[static_cast<size_t>(i)], "eab354", false, 0.0);
        deckKnobs[static_cast<size_t>(i)].onValueChange = [this, i]
        {
            if (!syncingDeck)
            {
                applyDeckKnobChange(i);
                repaint(deckCardArea);
            }
        };
        addAndMakeVisible(deckKnobs[static_cast<size_t>(i)]);
    }

    setupPresetBrowser();
    refreshPresetDisplay();

    // Default selection: Master Bus if this instance is Master, else own Track
    const bool isMaster = isMasterInstance();
    selectedTargetId = isMaster ? 0 : processor.getMyTrackId();
    updateRoleVisibility();
    selectModuleTab(ModuleTab::Eq);

    const float savedScale = nbundle::loadSavedUiScale("nMix", 1.0f, 0.75f, 1.50f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    applyUiScale(scaleIndex);

    timerCallback(); // Populate live MASTER button, phase toggle, and MeterBridge on frame 0!
    startTimerHz(30);
}

NMixAudioProcessorEditor::~NMixAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void NMixAudioProcessorEditor::configurePreviewState(int targetId, int oledViewIdx, int moduleTabIdx)
{
    const auto v = static_cast<OledView>(std::clamp(oledViewIdx, 0, 2));
    oled.setView(v);
    viewStageBtn.setToggleState(v == OledView::MixStage, juce::dontSendNotification);
    viewTonalBtn.setToggleState(v == OledView::TonalBalance, juce::dontSendNotification);
    viewPhaseBtn.setToggleState(v == OledView::ConflictsPhase, juce::dontSendNotification);
    selectTrackOrMaster(targetId);
    selectModuleTab(static_cast<ModuleTab>(std::clamp(moduleTabIdx, 0, 6)));
    updateRoleVisibility();
    timerCallback();
}

void NMixAudioProcessorEditor::applyUiScale(int idx)
{
    scaleIndex = std::clamp(idx, 0, static_cast<int>(kScales.size()) - 1);
    const float sc = kScales[static_cast<size_t>(scaleIndex)];
    scaleBtn.setButtonText(juce::String(static_cast<int>(std::round(sc * 100.0f))) + "%");
    nbundle::saveUiScale("nMix", sc);
    setScaleFactor(sc);
    setSize(kBaseW, kBaseH);
}

void NMixAudioProcessorEditor::setupPresetBrowser()
{
    nbundle::PresetBrowser::Adapter ad;
    ad.pluginName = "nMix";
    ad.filePatterns = "*.xml";
    ad.getUserDirectory = [] { return nbundle::getCanonicalUserPresetsDir("nMix"); };
    ad.listPresets = [this, ad]()
    {
        std::vector<nbundle::PresetEntry> list;
        for (int i = 0; i < static_cast<int>(NMix::kFactoryPresets.size()); ++i)
        {
            const auto& pr = NMix::kFactoryPresets[static_cast<size_t>(i)];
            list.push_back({ "factory:" + juce::String(i), pr.name, pr.category, false, i, {} });
        }
        const auto dir = ad.getUserDirectory();
        if (dir.isDirectory())
        {
            for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.xml"))
                list.push_back({ "user:" + f.getFullPathName(), f.getFileNameWithoutExtension(), "User", true, -1, f });
        }
        return list;
    };
    ad.getCurrentKey = [this]
    {
        return "factory:" + juce::String(processor.getCurrentProgram());
    };
    ad.loadPreset = [this](const nbundle::PresetEntry& e, juce::String& statusOut)
    {
        bool ok = false;
        if (!e.isUser && e.factoryIndex >= 0)
        {
            processor.setCurrentProgram(e.factoryIndex);
            ok = true;
        }
        else if (e.file.existsAsFile())
        {
            ok = processor.loadPresetFromFile(e.file);
        }
        if (ok)
        {
            refreshPresetDisplay();
            syncDeckFromSelectedTarget();
            statusOut = "Loaded: " + e.name;
        }
        return ok;
    };
    ad.onSaveAs = [this] { savePresetDialog(); };
    ad.onInit = [this] { processor.initPreset(); refreshPresetDisplay(); syncDeckFromSelectedTarget(); };
    ad.importPreset = [this, ad](const juce::File& file, juce::String& statusOut)
    {
        if (!processor.loadPresetFromFile(file))
        {
            statusOut = "Invalid nMix preset XML.";
            return false;
        }
        const auto dir = ad.getUserDirectory();
        dir.createDirectory();
        file.copyFileTo(dir.getChildFile(file.getFileName()));
        refreshPresetDisplay();
        syncDeckFromSelectedTarget();
        return true;
    };
    ad.onPresetChanged = [this] { refreshPresetDisplay(); syncDeckFromSelectedTarget(); };

    presetBrowser = std::make_unique<nbundle::PresetBrowser>(std::move(ad));
    addChildComponent(*presetBrowser);
}

void NMixAudioProcessorEditor::refreshPresetDisplay()
{
    const auto name = processor.getCurrentPresetName();
    const auto cat = processor.getCurrentPresetCategory();
    presetDisplay.setContent(cat == "User" ? "USER" : "FACTORY", name, cat, kGold);
}

void NMixAudioProcessorEditor::savePresetDialog()
{
    const auto dir = nbundle::getCanonicalUserPresetsDir("nMix");
    dir.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser>("Save nMix User Preset", dir.getChildFile("MyMix.xml"), "*.xml");
    juce::Component::SafePointer<NMixAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr) return;
                                 auto file = fc.getResult();
                                 if (file == juce::File()) return;
                                 if (!file.hasFileExtension(".xml")) file = file.withFileExtension(".xml");
                                 if (safeThis->processor.savePresetToFile(file))
                                 {
                                     safeThis->refreshPresetDisplay();
                                     if (safeThis->presetBrowser) safeThis->presetBrowser->refresh();
                                 }
                             });
}

void NMixAudioProcessorEditor::loadReferenceDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>("Load 1 or Multiple Reference Tracks for Averaged Tonal Balance",
                                                      juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                      "*.wav;*.aif;*.aiff;*.flac;*.mp3");
    juce::Component::SafePointer<NMixAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode
                                 | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::canSelectMultipleItems,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr) return;
                                 const auto files = fc.getResults();
                                 if (!files.isEmpty())
                                 {
                                     safeThis->processor.getHub().loadReferenceFilesAsync(files);
                                     safeThis->oled.setView(OledView::TonalBalance);
                                     safeThis->viewStageBtn.setToggleState(false, juce::dontSendNotification);
                                     safeThis->viewTonalBtn.setToggleState(true, juce::dontSendNotification);
                                     safeThis->viewPhaseBtn.setToggleState(false, juce::dontSendNotification);
                                     safeThis->updateRoleVisibility();
                                 }
                             });
}

bool NMixAudioProcessorEditor::isEditingOwnTrack() const noexcept
{
    return selectedTargetId != 0 && selectedTargetId == processor.getMyTrackId();
}

bool NMixAudioProcessorEditor::isMasterInstance() const noexcept
{
    return nbundle::dsp::loadInt(processor.getState(), NMix::params::kInstanceRole, 0) == 1;
}

void NMixAudioProcessorEditor::updateRoleVisibility()
{
    const bool master = isMasterInstance();
    const bool onStage = (oled.getView() == OledView::MixStage);
    const bool onTonal = (oled.getView() == OledView::TonalBalance);
    const auto ref = processor.getHub().getReferenceProfile();

    genreBox.setEnabled(master);
    globalRawBtn.setVisible(master);
    autoMixBtn.setVisible(master);
    loadRefBtn.setVisible(master);
    loadRefBtn.setToggleState(ref.loaded, juce::dontSendNotification);
    loadRefBtn.setButtonText(ref.loaded ? ("REF (" + juce::String(std::max(1, ref.trackCount)) + ")") : "REF WAV");

    yAxisBtn.setVisible(onStage);
    applyStageBtn.setVisible(master && onStage);
    autoAlignBtn.setVisible(master && onStage);
    resetScanBtn.setVisible(master && onStage);
    clearRefBtn.setVisible(master && onTonal && ref.loaded);

    if (!master && selectedTargetId != processor.getMyTrackId())
        selectedTargetId = processor.getMyTrackId();
}

bool NMixAudioProcessorEditor::getSelectedTrackState(NMix::TrackControlState& out) const
{
    if (selectedTargetId == 0)
        return false;
    if (isEditingOwnTrack())
    {
        out = processor.getDsp().readTrackStateFromParams();
        return true;
    }
    return processor.getHub().getTrackControlState(selectedTargetId, out);
}

void NMixAudioProcessorEditor::commitSelectedTrackState(const NMix::TrackControlState& st)
{
    if (selectedTargetId == 0)
        return;
    processor.getHub().sendTrackCommand(selectedTargetId, st);
}

void NMixAudioProcessorEditor::selectTrackOrMaster(int trackId)
{
    selectedTargetId = trackId;
    if (trackId && isMasterInstance())
    {
        const auto tracks = processor.getHub().getTrackSlotsSnapshot();
        for (int row = 0; row < static_cast<int>(tracks.size()); ++row)
            if (tracks[row]->id == trackId) roster.updateRange(static_cast<int>(tracks.size()), row);
    }
    syncDeckFromSelectedTarget();
    roster.repaint();
    oled.repaint();
    repaint(deckCardArea);
}

void NMixAudioProcessorEditor::selectModuleTab(ModuleTab tab)
{
    activeTab = tab;
    for (int i = 0; i < 7; ++i)
        moduleTabs[static_cast<size_t>(i)].setToggleState(static_cast<int>(tab) == i, juce::dontSendNotification);
    syncDeckFromSelectedTarget();
    repaint(deckCardArea);
}

void NMixAudioProcessorEditor::toggleActiveModulePower()
{
    if (syncingDeck || selectedTargetId == 0) return;
    NMix::TrackControlState st {};
    if (!getSelectedTrackState(st)) return;
    const bool on = modulePowerBtn.getToggleState();
    switch (activeTab)
    {
        case ModuleTab::Align: st.alignOn = on; break;
        case ModuleTab::Eq:    st.eqOn    = on; break;
        case ModuleTab::Comp:  st.compOn  = on; break;
        case ModuleTab::Sat:   st.satOn   = on; break;
        case ModuleTab::Width: st.widthOn = on; break;
        case ModuleTab::Space: st.spaceOn = on; break;
        default:               st.power   = on; break;
    }
    commitSelectedTrackState(st);
    repaint(deckCardArea);
}

void NMixAudioProcessorEditor::syncDeckFromSelectedTarget()
{
    syncingDeck = true;

    const bool masterSel = (selectedTargetId == 0);
    for (auto& tb : moduleTabs) tb.setVisible(!masterSel);
    targetRoleBox.setVisible(!masterSel);
    modulePowerBtn.setVisible(!masterSel);
    deckChoiceBox.setVisible(false);
    deckToggleBtn.setVisible(false);

    auto cfgKnob = [&](int idx, const juce::String& label, double mn, double mx, double step, double val,
                       const juce::String& valTxt, const juce::String& accentHex, bool bipolar = false, double defVal = 0.0)
    {
        auto& s = deckKnobs[static_cast<size_t>(idx)];
        s.setVisible(true);
        s.setRange(mn, mx, step);
        s.setDoubleClickReturnValue(true, defVal);
        s.getProperties().set("accent", accentHex);
        s.getProperties().set("bipolar", bipolar);
        s.setValue(val, juce::dontSendNotification);
        deckLabels[static_cast<size_t>(idx)] = label;
        deckValues[static_cast<size_t>(idx)] = valTxt;
    };

    if (masterSel)
    {
        auto& st = processor.getState();
        const float tonal   = nbundle::dsp::loadFloat(st, NMix::params::kMasterTonalAmt, 45.0f);
        const float glue    = nbundle::dsp::loadFloat(st, NMix::params::kMasterGlue, 30.0f);
        const float color   = nbundle::dsp::loadFloat(st, NMix::params::kMasterColor, 20.0f);
        const float width   = nbundle::dsp::loadFloat(st, NMix::params::kMasterWidth, 100.0f);
        const float drive   = nbundle::dsp::loadFloat(st, NMix::params::kMasterDrive, 2.0f);
        const float ceilDb  = nbundle::dsp::loadFloat(st, NMix::params::kMasterCeiling, -1.0f);
        const float preRing = nbundle::dsp::loadFloat(st, NMix::params::kPreRingGuard, 60.0f);

        activeKnobCount = 7;
        cfgKnob(0, "TONAL MATCH", 0.0, 100.0, 1.0, tonal, nbundle::fmtPct(tonal), "4ea8e8", false, 45.0);
        cfgKnob(1, "BUS GLUE",    0.0, 100.0, 1.0, glue,  nbundle::fmtPct(glue),  "eab354", false, 30.0);
        cfgKnob(2, "TAPE SHEEN",  0.0, 100.0, 1.0, color, nbundle::fmtPct(color), "e87b4a", false, 20.0);
        cfgKnob(3, "BUS WIDTH",  50.0, 150.0, 1.0, width, nbundle::fmtPct(width), "c78cff", true, 100.0);
        cfgKnob(4, "LIM DRIVE",   0.0,  12.0, 0.1, drive, nbundle::fmtDb(drive),  "eab354", false, 2.0);
        cfgKnob(5, "CEILING",    -3.0,  -0.1, 0.1, ceilDb, juce::String(ceilDb, 1) + " dBTP", "e05252", false, -1.0);
        cfgKnob(6, "PHASE GUARD", 0.0, 100.0, 1.0, preRing, nbundle::fmtPct(preRing), "42c288", false, 60.0);
    }
    else
    {
        NMix::TrackControlState s {};
        if (!getSelectedTrackState(s))
        {
            syncingDeck = false;
            return;
        }
        targetRoleBox.setSelectedId(std::clamp(s.trackRole, 0, NMix::kNumTrackRoles - 1) + 1, juce::dontSendNotification);

        switch (activeTab)
        {
            case ModuleTab::Stage:
                modulePowerBtn.setToggleState(s.power, juce::dontSendNotification);
                activeKnobCount = 7;
                cfgKnob(0, "PAN",        -100.0, 100.0, 0.5, s.pan,           fmtPan(s.pan), "eab354", true, 0.0);
                cfgKnob(1, "DEPTH",         0.0, 100.0, 0.5, s.depth,         nbundle::fmtPct(s.depth), "4ea8e8", false, 20.0);
                cfgKnob(2, "WIDTH",         0.0, 200.0, 1.0, s.widthPct,      nbundle::fmtPct(s.widthPct), "c78cff", true, 100.0);
                cfgKnob(3, "TRACK GAIN",  -24.0,  12.0, 0.1, s.gainDb,        nbundle::fmtDb(s.gainDb), "42c288", true, 0.0);
                cfgKnob(4, "SCULPT",        0.0, 100.0, 1.0, s.sculptAmount,  nbundle::fmtPct(s.sculptAmount), "42b8d4", false, 40.0);
                cfgKnob(5, "DENSITY",       0.0, 100.0, 1.0, s.densityAmount, nbundle::fmtPct(s.densityAmount), "eab354", false, 25.0);
                cfgKnob(6, "UNMASK",        0.0, 100.0, 1.0, s.unmaskAmount,  nbundle::fmtPct(s.unmaskAmount), "e87b4a", false, 45.0);
                break;

            case ModuleTab::Align:
                modulePowerBtn.setToggleState(s.alignOn, juce::dontSendNotification);
                deckToggleBtn.setVisible(true);
                deckToggleBtn.setButtonText("INVERT 180");
                deckToggleBtn.setToggleState(s.alignInvert, juce::dontSendNotification);
                activeKnobCount = 3;
                cfgKnob(0, "ALIGN DELAY", -15.0,  15.0, 0.01, s.alignDelayMs, juce::String(s.alignDelayMs, 2) + " ms", "42c288", true, 0.0);
                cfgKnob(1, "PHASE ROT",     0.0, 360.0, 1.0,  s.alignPhaseDeg, fmtDeg(s.alignPhaseDeg), "eab354", false, 0.0);
                cfgKnob(2, "PHASE FREQ",   60.0, 1200.0, 1.0, s.alignPhaseFreq, nbundle::fmtFreq(s.alignPhaseFreq), "4ea8e8", false, 220.0);
                break;

            case ModuleTab::Eq:
                modulePowerBtn.setToggleState(s.eqOn, juce::dontSendNotification);
                activeKnobCount = 7;
                cfgKnob(0, "HPF",       20.0,   300.0,  1.0, s.hpfHz,        nbundle::fmtFreq(s.hpfHz), "e87b4a", false, 24.0);
                cfgKnob(1, "LOW SHELF", -12.0,   12.0,  0.1, s.eqLowGain,    nbundle::fmtDb(s.eqLowGain), "e87b4a", true, 0.0);
                cfgKnob(2, "LMF GAIN",  -12.0,   12.0,  0.1, s.eqLmfGain,    nbundle::fmtDb(s.eqLmfGain), "eab354", true, 0.0);
                cfgKnob(3, "HMF GAIN",  -12.0,   12.0,  0.1, s.eqHmfGain,    nbundle::fmtDb(s.eqHmfGain), "4ea8e8", true, 0.0);
                cfgKnob(4, "HIGH SHELF",-12.0,   12.0,  0.1, s.eqHighGain,   nbundle::fmtDb(s.eqHighGain), "42c288", true, 0.0);
                cfgKnob(5, "SCULPT",      0.0,   100.0, 1.0, s.sculptAmount, nbundle::fmtPct(s.sculptAmount), "42b8d4", false, 40.0);
                cfgKnob(6, "UNMASK",      0.0,   100.0, 1.0, s.unmaskAmount, nbundle::fmtPct(s.unmaskAmount), "c78cff", false, 45.0);
                break;

            case ModuleTab::Comp:
                modulePowerBtn.setToggleState(s.compOn, juce::dontSendNotification);
                deckChoiceBox.setVisible(true);
                deckChoiceBox.clear(juce::dontSendNotification);
                deckChoiceBox.addItemList({ "PUNCH", "OPTO", "TIGHT" }, 1);
                deckChoiceBox.setSelectedId(std::clamp(s.compStyle, 0, 2) + 1, juce::dontSendNotification);
                activeKnobCount = 7;
                cfgKnob(0, "THRESH",    -40.0,   0.0, 0.1, s.compThresh,     nbundle::fmtDb(s.compThresh, false), "eab354", false, -16.0);
                cfgKnob(1, "RATIO",       1.0,  12.0, 0.1, s.compRatio,      juce::String(s.compRatio, 1) + ":1", "e87b4a", false, 3.0);
                cfgKnob(2, "ATTACK",      0.5,  80.0, 0.1, s.compAttack,     nbundle::fmtMs(s.compAttack), "4ea8e8", false, 12.0);
                cfgKnob(3, "RELEASE",    20.0, 600.0, 1.0, s.compRelease,    nbundle::fmtMs(s.compRelease), "42c288", false, 120.0);
                cfgKnob(4, "TRANSIENT",-100.0, 100.0, 1.0, s.transientPunch, (s.transientPunch > 0.5f ? "+" : "") + nbundle::fmtPct(s.transientPunch), "c78cff", true, 0.0);
                cfgKnob(5, "DENSITY",     0.0, 100.0, 1.0, s.densityAmount,  nbundle::fmtPct(s.densityAmount), "42b8d4", false, 25.0);
                cfgKnob(6, "CLIPPER",     0.0, 100.0, 1.0, s.clipperAmount,  nbundle::fmtPct(s.clipperAmount), "e05252", false, 20.0);
                break;

            case ModuleTab::Sat:
                modulePowerBtn.setToggleState(s.satOn, juce::dontSendNotification);
                deckChoiceBox.setVisible(true);
                deckChoiceBox.clear(juce::dontSendNotification);
                deckChoiceBox.addItemList({ "TAPE", "TUBE", "CONSOLE" }, 1);
                deckChoiceBox.setSelectedId(std::clamp(s.satModel, 0, 2) + 1, juce::dontSendNotification);
                activeKnobCount = 2;
                cfgKnob(0, "DRIVE",   0.0, 100.0, 1.0, s.satDrive, nbundle::fmtPct(s.satDrive), "e87b4a", false, 22.0);
                cfgKnob(1, "TONE", -100.0, 100.0, 1.0, s.satTone,  (s.satTone > 0.5f ? "+" : "") + nbundle::fmtPct(s.satTone), "eab354", true, 0.0);
                break;

            case ModuleTab::Width:
                modulePowerBtn.setToggleState(s.widthOn, juce::dontSendNotification);
                activeKnobCount = 3;
                cfgKnob(0, "STEREO WIDTH", 0.0, 200.0, 1.0, s.widthPct,    nbundle::fmtPct(s.widthPct), "c78cff", true, 100.0);
                cfgKnob(1, "BASS MONO",   20.0, 300.0, 1.0, s.monoMakerHz, nbundle::fmtFreq(s.monoMakerHz), "4ea8e8", false, 100.0);
                cfgKnob(2, "PAN",       -100.0, 100.0, 0.5, s.pan,         fmtPan(s.pan), "eab354", true, 0.0);
                break;

            case ModuleTab::Space:
                modulePowerBtn.setToggleState(s.spaceOn, juce::dontSendNotification);
                deckChoiceBox.setVisible(true);
                deckChoiceBox.clear(juce::dontSendNotification);
                deckChoiceBox.addItemList({ "1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2", "1/1" }, 1);
                deckChoiceBox.setSelectedId(std::clamp(s.delayDiv, 0, 11) + 1, juce::dontSendNotification);
                activeKnobCount = 4;
                cfgKnob(0, "REVERB SEND", 0.0, 100.0, 1.0,  s.reverbSend,  nbundle::fmtPct(s.reverbSend), "4ea8e8", false, 12.0);
                cfgKnob(1, "DECAY",       0.3,   3.8, 0.05, s.reverbDecay, juce::String(s.reverbDecay, 2) + " s", "42b8d4", false, 1.4);
                cfgKnob(2, "DELAY SEND",  0.0, 100.0, 1.0,  s.delaySend,   nbundle::fmtPct(s.delaySend), "c78cff", false, 0.0);
                cfgKnob(3, "STAGE DEPTH", 0.0, 100.0, 0.5,  s.depth,       nbundle::fmtPct(s.depth), "eab354", false, 20.0);
                break;
        }
    }

    for (int i = activeKnobCount; i < kMaxDeckKnobs; ++i)
        deckKnobs[static_cast<size_t>(i)].setVisible(false);

    syncingDeck = false;
    resized();
}

void NMixAudioProcessorEditor::applyDeckKnobChange(int idx)
{
    const float val = static_cast<float>(deckKnobs[static_cast<size_t>(idx)].getValue());

    if (selectedTargetId == 0)
    {
        auto& st = processor.getState();
        switch (idx)
        {
            case 0: nbundle::dsp::setParamPlain(st, NMix::params::kMasterTonalAmt, val); deckValues[0] = nbundle::fmtPct(val); break;
            case 1: nbundle::dsp::setParamPlain(st, NMix::params::kMasterGlue,     val); deckValues[1] = nbundle::fmtPct(val); break;
            case 2: nbundle::dsp::setParamPlain(st, NMix::params::kMasterColor,    val); deckValues[2] = nbundle::fmtPct(val); break;
            case 3: nbundle::dsp::setParamPlain(st, NMix::params::kMasterWidth,    val); deckValues[3] = nbundle::fmtPct(val); break;
            case 4: nbundle::dsp::setParamPlain(st, NMix::params::kMasterDrive,    val); deckValues[4] = nbundle::fmtDb(val); break;
            case 5: nbundle::dsp::setParamPlain(st, NMix::params::kMasterCeiling,  val); deckValues[5] = juce::String(val, 1) + " dBTP"; break;
            case 6: nbundle::dsp::setParamPlain(st, NMix::params::kPreRingGuard,   val); deckValues[6] = nbundle::fmtPct(val); break;
            default: break;
        }
        return;
    }

    NMix::TrackControlState s {};
    if (!getSelectedTrackState(s)) return;

    switch (activeTab)
    {
        case ModuleTab::Stage:
            if (idx == 0) { s.pan = val; deckValues[0] = fmtPan(val); }
            else if (idx == 1) { s.depth = val; deckValues[1] = nbundle::fmtPct(val); }
            else if (idx == 2) { s.widthPct = val; deckValues[2] = nbundle::fmtPct(val); }
            else if (idx == 3) { s.gainDb = val; deckValues[3] = nbundle::fmtDb(val); }
            else if (idx == 4) { s.sculptAmount = val; deckValues[4] = nbundle::fmtPct(val); }
            else if (idx == 5) { s.densityAmount = val; deckValues[5] = nbundle::fmtPct(val); }
            else if (idx == 6) { s.unmaskAmount = val; deckValues[6] = nbundle::fmtPct(val); }
            break;
        case ModuleTab::Align:
            if (idx == 0) { s.alignDelayMs = val; deckValues[0] = juce::String(val, 2) + " ms"; }
            else if (idx == 1) { s.alignPhaseDeg = val; deckValues[1] = fmtDeg(val); }
            else if (idx == 2) { s.alignPhaseFreq = val; deckValues[2] = nbundle::fmtFreq(val); }
            break;
        case ModuleTab::Eq:
            if (idx == 0) { s.hpfHz = val; deckValues[0] = nbundle::fmtFreq(val); }
            else if (idx == 1) { s.eqLowGain = val; deckValues[1] = nbundle::fmtDb(val); }
            else if (idx == 2) { s.eqLmfGain = val; deckValues[2] = nbundle::fmtDb(val); }
            else if (idx == 3) { s.eqHmfGain = val; deckValues[3] = nbundle::fmtDb(val); }
            else if (idx == 4) { s.eqHighGain = val; deckValues[4] = nbundle::fmtDb(val); }
            else if (idx == 5) { s.sculptAmount = val; deckValues[5] = nbundle::fmtPct(val); }
            else if (idx == 6) { s.unmaskAmount = val; deckValues[6] = nbundle::fmtPct(val); }
            break;
        case ModuleTab::Comp:
            if (idx == 0) { s.compThresh = val; deckValues[0] = nbundle::fmtDb(val, false); }
            else if (idx == 1) { s.compRatio = val; deckValues[1] = juce::String(val, 1) + ":1"; }
            else if (idx == 2) { s.compAttack = val; deckValues[2] = nbundle::fmtMs(val); }
            else if (idx == 3) { s.compRelease = val; deckValues[3] = nbundle::fmtMs(val); }
            else if (idx == 4) { s.transientPunch = val; deckValues[4] = (val > 0.5f ? "+" : "") + nbundle::fmtPct(val); }
            else if (idx == 5) { s.densityAmount = val; deckValues[5] = nbundle::fmtPct(val); }
            else if (idx == 6) { s.clipperAmount = val; deckValues[6] = nbundle::fmtPct(val); }
            break;
        case ModuleTab::Sat:
            if (idx == 0) { s.satDrive = val; deckValues[0] = nbundle::fmtPct(val); }
            else if (idx == 1) { s.satTone = val; deckValues[1] = (val > 0.5f ? "+" : "") + nbundle::fmtPct(val); }
            break;
        case ModuleTab::Width:
            if (idx == 0) { s.widthPct = val; deckValues[0] = nbundle::fmtPct(val); }
            else if (idx == 1) { s.monoMakerHz = val; deckValues[1] = nbundle::fmtFreq(val); }
            else if (idx == 2) { s.pan = val; deckValues[2] = fmtPan(val); }
            break;
        case ModuleTab::Space:
            if (idx == 0) { s.reverbSend = val; deckValues[0] = nbundle::fmtPct(val); }
            else if (idx == 1) { s.reverbDecay = val; deckValues[1] = juce::String(val, 2) + " s"; }
            else if (idx == 2) { s.delaySend = val; deckValues[2] = nbundle::fmtPct(val); }
            else if (idx == 3) { s.depth = val; deckValues[3] = nbundle::fmtPct(val); }
            break;
    }

    commitSelectedTrackState(s);
    oled.repaint();
}

void NMixAudioProcessorEditor::applyDeckChoiceChange(int choiceIdx)
{
    if (selectedTargetId == 0) return;
    NMix::TrackControlState s {};
    if (!getSelectedTrackState(s)) return;
    if (activeTab == ModuleTab::Comp)  s.compStyle = choiceIdx;
    if (activeTab == ModuleTab::Sat)   s.satModel  = choiceIdx;
    if (activeTab == ModuleTab::Space) s.delayDiv  = choiceIdx;
    commitSelectedTrackState(s);
}

void NMixAudioProcessorEditor::timerCallback()
{
    const bool isMaster = isMasterInstance();
    if (!isMaster)
    {
        const auto revision = processor.getMySlot()->controlRevision.load(std::memory_order_acquire);
        if (displayedRevision != revision)
        {
            displayedRevision = revision;
            syncDeckFromSelectedTarget();
            repaint(deckCardArea);
        }
    }
    roster.updateRange(isMaster ? static_cast<int>(processor.getHub().getTrackSlotsSnapshot().size()) : 0);
    roleTrackBtn.setToggleState(!isMaster, juce::dontSendNotification);
    roleMasterBtn.setToggleState(isMaster, juce::dontSendNotification);
    updateRoleVisibility();
    const int hubGenreId = static_cast<int>(processor.getHub().getGlobalGenre()) + 1;
    if (genreBox.getSelectedId() != hubGenreId)
        genreBox.setSelectedId(hubGenreId, juce::dontSendNotification);
    powerBtn.setToggleState(nbundle::dsp::loadBool(processor.getState(), NMix::params::kPower, true), juce::dontSendNotification);
    globalRawBtn.setToggleState(processor.getHub().isGlobalBypass(), juce::dontSendNotification);
    phaseLinBtn.setEnabled(isMaster || processor.getHub().isGlobalPhaseLinear());
    phaseLinBtn.setToggleState(processor.getHub().isGlobalPhaseLinear() &&
        (isMaster || nbundle::dsp::loadBool(processor.getState(), NMix::params::kPhaseLinearMode, true)), juce::dontSendNotification);

    const auto m = processor.getMeters();
    meterBridge.setLevels(m.inDbL, m.inDbR, m.outDbL, m.outDbR, m.grDb, true);

    oled.repaint();
    roster.repaint();
}

void NMixAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(kBgObsidian);

    // Top Header Bar
    auto header = juce::Rectangle<int>(0, 0, getWidth(), 48);
    g.setGradientFill(juce::ColourGradient(kBgHeader.brighter(0.06f), 0.0f, 0.0f,
                                           kBgHeader.darker(0.08f), 0.0f, 48.0f, false));
    g.fillRect(header);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(getWidth()));

    drawBrandBadge(g, { 12, 4, 118, 40 }, "nMix", "AI MIX CONSOLE");

    // Bottom Cards
    nbundle::drawCard(g, rosterCardArea, isMasterInstance() ? "MIX CHANNELS" : "THIS TRACK", isMasterInstance() ? kGold : kSky);

    juce::String deckTitle = "MASTER BUS FINISHING & TONAL BALANCE";
    juce::Colour deckAccent = kGold;
    if (selectedTargetId != 0)
    {
        auto tracks = processor.getHub().getTrackSlotsSnapshot();
        for (const auto& s : tracks)
        {
            if (s->id == selectedTargetId)
            {
                std::lock_guard<std::mutex> lock(s->stateMutex);
                const auto role = static_cast<NMix::TrackRole>(std::clamp(s->resolvedRole.load(std::memory_order_relaxed), 0, NMix::kNumTrackRoles - 1));
                deckTitle = "TRACK RACK  |  " + s->trackName.toUpperCase()
                          + "  (" + NMix::trackRoleName(role) + ")  |  "
                          + juce::String::fromUTF8("\xce\xa6 ")
                          + juce::String(s->phaseBeforeDeg.load(std::memory_order_relaxed), 1)
                          + juce::String::fromUTF8("\xc2\xb0 -> ")
                          + juce::String(s->phaseAfterDeg.load(std::memory_order_relaxed), 1)
                          + juce::String::fromUTF8("\xc2\xb0");
                deckAccent = colourForRole(role);
                break;
            }
        }
    }
    nbundle::drawCard(g, deckCardArea, deckTitle, deckAccent);

    // Draw knob readouts for active knobs
    for (int i = 0; i < activeKnobCount; ++i)
        if (deckKnobs[static_cast<size_t>(i)].isVisible())
            nbundle::drawKnobReadout(g, deckKnobs[static_cast<size_t>(i)],
                                     deckLabels[static_cast<size_t>(i)],
                                     deckValues[static_cast<size_t>(i)]);

    // Footer tip line inside deck card
    g.setFont(makeUiFont(9.0f));
    g.setColour(kTextDim);
    const juce::String foot = (selectedTargetId == 0)
        ? "MASTER BUS: Smooth 8-Band Tonal Balance Match + Analytical nPhase FIR + Bus Glue + BS.1770-4 True Peak Limiter"
        : "Drag capsules on 2.5D Stage (Pan / Depth / Width Edges)  |  Right-click any knob to type exact value  |  Use the channel list to select overlapping tracks";
    g.drawText(foot, deckCardArea.getX() + 14, deckCardArea.getBottom() - 20, deckCardArea.getWidth() - 28, 14, juce::Justification::centredLeft);
}

void NMixAudioProcessorEditor::resized()
{
    const int w = getWidth();
    const int h = getHeight();

    // Top Header Bar (48 px)
    int x = 136;
    const int hy = 10, hh = 28;
    powerBtn.setBounds(x, hy, 28, hh); x += 34;
    roleTrackBtn.setBounds(x, hy, 54, hh); x += 56;
    roleMasterBtn.setBounds(x, hy, 62, hh); x += 68;

    prevPresetBtn.setBounds(x, hy, 22, hh); x += 24;
    presetDisplay.setBounds(x, hy, 210, hh); x += 212;
    nextPresetBtn.setBounds(x, hy, 22, hh); x += 26;
    savePresetBtn.setBounds(x, hy, 44, hh); x += 48;
    undoBtn.setBounds(x, hy, 44, hh); x += 46;
    redoBtn.setBounds(x, hy, 44, hh); x += 50;

    genreBox.setBounds(x, hy, 128, hh); x += 132;
    loadRefBtn.setBounds(x, hy, 66, hh); x += 70;
    autoMixBtn.setBounds(x, hy, 78, hh); x += 82;
    globalRawBtn.setBounds(x, hy, 62, hh); x += 66;
    phaseLinBtn.setBounds(x, hy, 72, hh); x += 76;
    scaleBtn.setBounds(w - 58, hy, 46, hh);

    // Main Content Area
    const int pad = 10;
    const int meterW = 76;
    const int contentW = w - pad * 3 - meterW;
    const int bodyY = 56;
    const int bodyH = h - bodyY - pad;

    meterBridge.setBounds(w - pad - meterW, bodyY, meterW, bodyH);

    // Top Hero OLED (326 px tall)
    const int oledH = 328;
    oled.setBounds(pad, bodyY, contentW, oledH);

    // View buttons & stage actions docked cleanly in top-right of OLED
    int ox = oled.getRight() - 12;
    const int oy = oled.getY() + 8;
    const int oh = 22;
    viewPhaseBtn.setBounds(ox - 122, oy, 122, oh); ox -= 126;
    viewTonalBtn.setBounds(ox - 104, oy, 104, oh); ox -= 108;
    viewStageBtn.setBounds(ox - 80, oy, 80, oh); ox -= 88;
    clearRefBtn.setBounds(ox - 68, oy, 68, oh);
    autoAlignBtn.setBounds(ox - 78, oy, 78, oh); ox -= 82;
    applyStageBtn.setBounds(ox - 84, oy, 84, oh); ox -= 88;
    resetScanBtn.setBounds(ox - 78, oy, 78, oh); ox -= 82;
    yAxisBtn.setBounds(ox - 64, oy, 64, oh);

    // Bottom Console Deck
    const int deckY = bodyY + oledH + 10;
    const int deckH = bodyH - oledH - 10;
    const int rosterW = 226;

    rosterCardArea = { pad, deckY, rosterW, deckH };
    roster.setBounds(rosterCardArea.reduced(8).withTrimmedTop(22));

    deckCardArea = { pad + rosterW + 10, deckY, contentW - rosterW - 10, deckH };

    // Inside Deck Card: Top Module Bar + Spacious Tactile Knob Row
    const int innerX = deckCardArea.getX() + 14;
    const int innerW = deckCardArea.getWidth() - 28;
    const int tabY = deckCardArea.getY() + 34;

    if (selectedTargetId != 0)
    {
        int tx = innerX;
        const int tabW = 80;
        for (int i = 0; i < 7; ++i)
        {
            const int tw = (i == 2) ? 98 : tabW;
            moduleTabs[static_cast<size_t>(i)].setBounds(tx, tabY, tw, 24);
            tx += tw + 5;
        }
        modulePowerBtn.setBounds(deckCardArea.getRight() - 102, tabY, 88, 24);
        targetRoleBox.setBounds(deckCardArea.getRight() - 208, tabY, 98, 24);
    }

    // Optional choice / toggle pill row below module tabs
    const int optY = tabY + 32;
    if (deckChoiceBox.isVisible())
        deckChoiceBox.setBounds(innerX, optY, 126, 24);
    if (deckToggleBtn.isVisible())
        deckToggleBtn.setBounds(innerX, optY, 108, 24);

    // Center the active knobs cleanly with generous studio spacing
    const int knobSize = 68;
    const int knobY = deckCardArea.getY() + (selectedTargetId == 0 ? 96 : 122);
    const int n = std::max(1, activeKnobCount);
    const int spacing = std::min(118, innerW / n);
    const int totalW = spacing * n;
    const int startX = innerX + (innerW - totalW) / 2;

    for (int i = 0; i < activeKnobCount; ++i)
    {
        const int kx = startX + i * spacing + (spacing - knobSize) / 2;
        deckKnobs[static_cast<size_t>(i)].setBounds(kx, knobY, knobSize, knobSize);
    }

    if (presetBrowser)
        presetBrowser->setBounds(getLocalBounds());
}

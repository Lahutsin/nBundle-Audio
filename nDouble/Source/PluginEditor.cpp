#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int kBaseW = 1000;
constexpr int kBaseH = 560;
constexpr std::array<float, 4> kScales { 0.75f, 1.0f, 1.25f, 1.5f };
constexpr std::array<const char*, 4> kScaleLabels { "75%", "100%", "125%", "150%" };
} // namespace

//==============================================================================
// DoubleOledDisplay
//==============================================================================
DoubleOledDisplay::DoubleOledDisplay(NDoubleAudioProcessor& proc)
    : processor(proc)
{
    for (int i = 0; i < NDouble::params::kVoiceModeCount; ++i)
    {
        auto& btn = voiceModeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NDouble::params::kVoiceModeNames[static_cast<size_t>(i)]);
        btn.setClickingTogglesState(false);
        btn.getProperties().set("accent", "eab354");
        btn.onClick = [this, i]
        {
            if (onVoiceModeClicked)
                onVoiceModeClicked(i);
        };
        addAndMakeVisible(btn);
    }
}

void DoubleOledDisplay::updateData(const NDouble::MeterSnapshot& meters)
{
    latestMeters = meters;
    scopeHistory = processor.getDsp().getScopeHistory();

    const int voiceMode = nbundle::dsp::loadInt(processor.getState(), NDouble::params::kVoices, 1);
    for (int i = 0; i < NDouble::params::kVoiceModeCount; ++i)
        voiceModeBtns[static_cast<size_t>(i)].setToggleState(i == voiceMode, juce::dontSendNotification);

    repaint();
}

void DoubleOledDisplay::resized()
{
    voiceModeBtns[0].setBounds(12, 8, 82, 22);
    voiceModeBtns[1].setBounds(98, 8, 82, 22);
}

juce::Rectangle<float> DoubleOledDisplay::getCloudZone() const noexcept
{
    const auto b = getLocalBounds().toFloat();
    return { 12.0f, 38.0f, 604.0f, b.getHeight() - 48.0f };
}

juce::Point<float> DoubleOledDisplay::getVoiceNodePos(int voiceIndex, const juce::Rectangle<float>& cloudZone) const noexcept
{
    auto& apvts = processor.getState();
    const float panOff = nbundle::dsp::loadFloat(apvts, NDouble::params::kVoicePan[static_cast<size_t>(voiceIndex)], 0.0f);
    const float trimDb = nbundle::dsp::loadFloat(apvts, NDouble::params::kVoiceTrim[static_cast<size_t>(voiceIndex)], 0.0f);
    const float pan = std::clamp(static_cast<float>(NDouble::Processor::kVoicePanBase[static_cast<size_t>(voiceIndex)]) + panOff, -1.0f, 1.0f);

    const float cx = cloudZone.getCentreX();
    const float cy = cloudZone.getCentreY();
    const float halfW = cloudZone.getWidth() * 0.42f;
    const float halfH = cloudZone.getHeight() * 0.37f;

    const float vx = cx + pan * halfW * 0.90f;
    const float vy = (trimDb >= 0.0f)
        ? (cy - (std::clamp(trimDb, 0.0f, 6.0f) / 6.0f) * halfH)
        : (cy + (std::clamp(-trimDb, 0.0f, 12.0f) / 12.0f) * halfH);
    return { vx, vy };
}

int DoubleOledDisplay::hitTestVoiceNode(juce::Point<float> pos) const noexcept
{
    const auto cloudZone = getCloudZone();
    if (!cloudZone.contains(pos))
        return -1;

    const int activeCount = (nbundle::dsp::loadInt(processor.getState(), NDouble::params::kVoices, 1) == 1) ? 4 : 2;
    int bestIdx = -1;
    float bestDist = 20.0f;
    for (int v = 0; v < activeCount; ++v)
    {
        const float d = getVoiceNodePos(v, cloudZone).getDistanceFrom(pos);
        if (d < bestDist)
        {
            bestDist = d;
            bestIdx = v;
        }
    }
    return bestIdx;
}

void DoubleOledDisplay::resetVoice(int voiceIndex)
{
    auto& apvts = processor.getState();
    if (voiceIndex >= 0 && voiceIndex < NDouble::Processor::kNumVoices)
    {
        nbundle::dsp::setParamPlain(apvts, NDouble::params::kVoicePan[static_cast<size_t>(voiceIndex)], 0.0f);
        nbundle::dsp::setParamPlain(apvts, NDouble::params::kVoiceTrim[static_cast<size_t>(voiceIndex)], 0.0f);
    }
    else
    {
        for (int v = 0; v < NDouble::Processor::kNumVoices; ++v)
        {
            nbundle::dsp::setParamPlain(apvts, NDouble::params::kVoicePan[static_cast<size_t>(v)], 0.0f);
            nbundle::dsp::setParamPlain(apvts, NDouble::params::kVoiceTrim[static_cast<size_t>(v)], 0.0f);
        }
    }
    repaint();
}

void DoubleOledDisplay::mouseMove(const juce::MouseEvent& e)
{
    const int hit = hitTestVoiceNode(e.position);
    if (hit != hoveredVoice)
    {
        hoveredVoice = hit;
        setMouseCursor(hoveredVoice >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void DoubleOledDisplay::mouseDown(const juce::MouseEvent& e)
{
    const int hit = hitTestVoiceNode(e.position);
    if (hit >= 0)
    {
        draggedVoice = hit;
        hoveredVoice = hit;
        auto& apvts = processor.getState();
        if (auto* pPan = apvts.getParameter(NDouble::params::kVoicePan[static_cast<size_t>(draggedVoice)]))
            pPan->beginChangeGesture();
        if (auto* pTrim = apvts.getParameter(NDouble::params::kVoiceTrim[static_cast<size_t>(draggedVoice)]))
            pTrim->beginChangeGesture();
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        repaint();
    }
}

void DoubleOledDisplay::mouseDrag(const juce::MouseEvent& e)
{
    if (draggedVoice < 0 || draggedVoice >= NDouble::Processor::kNumVoices)
        return;

    const auto cloudZone = getCloudZone();
    const float cx = cloudZone.getCentreX();
    const float cy = cloudZone.getCentreY();
    const float halfW = cloudZone.getWidth() * 0.42f;
    const float halfH = cloudZone.getHeight() * 0.37f;

    const float targetPan = std::clamp((e.position.x - cx) / std::max(1.0f, halfW * 0.90f), -1.0f, 1.0f);
    const float basePan = static_cast<float>(NDouble::Processor::kVoicePanBase[static_cast<size_t>(draggedVoice)]);
    const float panOffset = std::clamp(targetPan - basePan, -1.0f, 1.0f);

    const float dy = cy - e.position.y;
    const float trimDb = (dy >= 0.0f)
        ? std::clamp((dy / std::max(1.0f, halfH)) * 6.0f, 0.0f, 6.0f)
        : std::clamp((dy / std::max(1.0f, halfH)) * 12.0f, -12.0f, 0.0f);

    auto& apvts = processor.getState();
    nbundle::dsp::setParamPlain(apvts, NDouble::params::kVoicePan[static_cast<size_t>(draggedVoice)], panOffset);
    nbundle::dsp::setParamPlain(apvts, NDouble::params::kVoiceTrim[static_cast<size_t>(draggedVoice)], trimDb);
    repaint();
}

void DoubleOledDisplay::mouseUp(const juce::MouseEvent& e)
{
    if (draggedVoice >= 0 && draggedVoice < NDouble::Processor::kNumVoices)
    {
        auto& apvts = processor.getState();
        if (auto* pPan = apvts.getParameter(NDouble::params::kVoicePan[static_cast<size_t>(draggedVoice)]))
            pPan->endChangeGesture();
        if (auto* pTrim = apvts.getParameter(NDouble::params::kVoiceTrim[static_cast<size_t>(draggedVoice)]))
            pTrim->endChangeGesture();
        draggedVoice = -1;
        hoveredVoice = hitTestVoiceNode(e.position);
        setMouseCursor(hoveredVoice >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void DoubleOledDisplay::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto cloudZone = getCloudZone();
    if (!cloudZone.contains(e.position))
        return;
    const int hit = hitTestVoiceNode(e.position);
    resetVoice(hit); // -1 resets all voices; >= 0 resets that specific voice
}

void DoubleOledDisplay::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    const auto b = getLocalBounds().toFloat();

    // Recessed OLED well
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(b, 8.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(b.reduced(0.5f), 8.0f, 1.0f);

    auto& apvts = processor.getState();
    const bool powerOn = nbundle::dsp::loadBool(apvts, NDouble::params::kPower, true);
    const float detune = nbundle::dsp::loadFloat(apvts, NDouble::params::kDetune, 14.0f);
    const float spread = nbundle::dsp::loadFloat(apvts, NDouble::params::kDelaySpread, 16.0f);
    const float formant = nbundle::dsp::loadFloat(apvts, NDouble::params::kFormantSpread, 25.0f);
    const float hpfHz = nbundle::dsp::loadFloat(apvts, NDouble::params::kHpf, 120.0f);
    const float lpfHz = nbundle::dsp::loadFloat(apvts, NDouble::params::kLpf, 14000.0f);
    const float lowMonoHz = nbundle::dsp::loadFloat(apvts, NDouble::params::kLowMonoFreq, 20.0f);
    const float widthPct = nbundle::dsp::loadFloat(apvts, NDouble::params::kWidth, 120.0f);

    // Top summary bar inside OLED
    {
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(kTextMuted);
        const juce::String summary = "DETUNE: " + juce::String(detune, 1) + " ct   |   SPREAD: "
                                   + juce::String(spread, 1) + " ms   |   FORMANT: "
                                   + (formant > 0.5f ? "+" : "") + juce::String(static_cast<int>(std::round(formant))) + "%";
        g.drawText(summary, 194, 8, 430, 22, juce::Justification::centredLeft);

        const float corr = latestMeters.correlation;
        const juce::Colour corrCol = (corr < 0.0f) ? kCoral : (corr < 0.35f ? kGold : kEmerald);
        g.setColour(corrCol);
        g.drawText("STEREO CORR: " + juce::String(corr >= 0.0f ? "+" : "") + juce::String(corr, 2)
                       + "   |   WIDTH: " + juce::String(static_cast<int>(std::round(widthPct))) + "%",
                   624, 8, 254, 22, juce::Justification::centredRight);
    }

    // Left Zone: Interactive Voice Stage (Drag: Pan / Level, Double-Click: Reset)
    const juce::Rectangle<float> cloudZone = getCloudZone();
    g.setColour(juce::Colour(0xff0e1118));
    g.fillRoundedRectangle(cloudZone, 6.0f);
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawRoundedRectangle(cloudZone, 6.0f, 1.0f);

    const float cx = cloudZone.getCentreX();
    const float cy = cloudZone.getCentreY();

    // Grid lines
    g.setColour(kCardBorder.withAlpha(0.45f));
    g.drawHorizontalLine(static_cast<int>(cy), cloudZone.getX() + 10.0f, cloudZone.getRight() - 10.0f);
    g.drawVerticalLine(static_cast<int>(cx), cloudZone.getY() + 10.0f, cloudZone.getBottom() - 10.0f);
    g.drawHorizontalLine(static_cast<int>(cy - cloudZone.getHeight() * 0.25f), cloudZone.getX() + 16.0f, cloudZone.getRight() - 16.0f);
    g.drawHorizontalLine(static_cast<int>(cy + cloudZone.getHeight() * 0.25f), cloudZone.getX() + 16.0f, cloudZone.getRight() - 16.0f);

    // Axis labels
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kTextDim);
    g.drawText("L", static_cast<int>(cloudZone.getX()) + 8, static_cast<int>(cy) - 14, 16, 12, juce::Justification::left);
    g.drawText("R", static_cast<int>(cloudZone.getRight()) - 24, static_cast<int>(cy) - 14, 16, 12, juce::Justification::right);
    g.drawText("+6 dB", static_cast<int>(cx) + 6, static_cast<int>(cloudZone.getY()) + 4, 48, 12, juce::Justification::left);
    g.drawText("-12 dB", static_cast<int>(cx) + 6, static_cast<int>(cloudZone.getBottom()) - 16, 48, 12, juce::Justification::left);
    g.drawText("VOICE STAGE  (DRAG PAN / LEVEL  |  DBL-CLICK RESET)", static_cast<int>(cloudZone.getX()) + 10, static_cast<int>(cloudZone.getY()) + 4, 310, 12, juce::Justification::left);

    // Dry Center Reference
    g.setColour(kGold.withAlpha(powerOn ? 0.85f : 0.35f));
    g.fillEllipse(cx - 5.0f, cy - 5.0f, 10.0f, 10.0f);
    g.setColour(kGold.withAlpha(0.25f));
    g.drawEllipse(cx - 10.0f, cy - 10.0f, 20.0f, 20.0f, 1.0f);
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kGold);
    g.drawText("DRY", static_cast<int>(cx) - 16, static_cast<int>(cy) + 11, 32, 11, juce::Justification::centred);

    // Voice Nodes
    constexpr std::array<const char*, 4> kVoiceNames { "L1", "R1", "L2", "R2" };
    const std::array<juce::Colour, 4> kVoiceColors { kSky, kGold, kModAccent, kCoral };
    const int activeCount = (nbundle::dsp::loadInt(apvts, NDouble::params::kVoices, 1) == 1) ? 4 : 2;

    for (int v = 0; v < activeCount; ++v)
    {
        const auto& vt = latestMeters.voices[static_cast<size_t>(v)];
        const auto pt = getVoiceNodePos(v, cloudZone);
        const float vx = pt.x;
        const float vy = pt.y;
        const bool isActiveDrag = (v == draggedVoice);
        const bool isHover = (v == hoveredVoice);
        const juce::Colour col = kVoiceColors[static_cast<size_t>(v)].withAlpha(powerOn ? 1.0f : 0.35f);

        // Vector from DRY to voice
        juce::Path link;
        link.startNewSubPath(cx, cy);
        link.quadraticTo((cx + vx) * 0.5f, cy, vx, vy);
        g.setColour(col.withAlpha(isActiveDrag ? 0.55f : 0.28f));
        g.strokePath(link, juce::PathStrokeType(isActiveDrag ? 2.0f : 1.4f));

        // Delay halo proportional to delayMs & live envelope
        const float haloR = 11.0f + (vt.delayMs / 40.0f) * 16.0f + vt.level * 5.0f;
        g.setColour(col.withAlpha(0.14f + vt.level * 0.14f));
        g.fillEllipse(vx - haloR, vy - haloR, haloR * 2.0f, haloR * 2.0f);
        g.setColour(col.withAlpha(isHover || isActiveDrag ? 0.85f : 0.45f));
        g.drawEllipse(vx - haloR, vy - haloR, haloR * 2.0f, haloR * 2.0f, isHover || isActiveDrag ? 1.5f : 1.0f);

        if (isHover || isActiveDrag)
        {
            g.setColour(kGold.withAlpha(isActiveDrag ? 0.95f : 0.65f));
            g.drawEllipse(vx - 11.0f, vy - 11.0f, 22.0f, 22.0f, 1.5f);
        }

        // Core node
        g.setColour(col);
        g.fillEllipse(vx - 8.0f, vy - 8.0f, 16.0f, 16.0f);
        g.setColour(kBgObsidian);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.drawText(kVoiceNames[static_cast<size_t>(v)],
                   static_cast<int>(vx) - 10, static_cast<int>(vy) - 6, 20, 12, juce::Justification::centred);

        // Telemetry label next to node (pitch + delay, or pan + trim when dragging/trimmed)
        const float trimDb = nbundle::dsp::loadFloat(apvts, NDouble::params::kVoiceTrim[static_cast<size_t>(v)], 0.0f);
        const float panOff = nbundle::dsp::loadFloat(apvts, NDouble::params::kVoicePan[static_cast<size_t>(v)], 0.0f);
        const float panVal = std::clamp(static_cast<float>(NDouble::Processor::kVoicePanBase[static_cast<size_t>(v)]) + panOff, -1.0f, 1.0f);

        juce::String tag;
        if (isActiveDrag || std::abs(trimDb) > 0.15f)
        {
            const int panPct = static_cast<int>(std::round(std::abs(panVal) * 100.0f));
            const juce::String panTag = (panPct < 3) ? "C" : ((panVal < 0.0f ? "L" : "R") + juce::String(panPct));
            const juce::String trimTag = (trimDb >= 0.05f ? "+" : "") + juce::String(trimDb, 1) + "dB";
            tag = panTag + "  " + trimTag;
        }
        else
        {
            const juce::String pitchTag = (std::abs(vt.cents) >= 100.0f)
                ? ((vt.cents >= 0.0f ? "+" : "") + juce::String(vt.cents / 100.0f, 1) + "st")
                : ((vt.cents >= 0.0f ? "+" : "") + juce::String(vt.cents, 1) + "c");
            tag = pitchTag + "  " + juce::String(vt.delayMs, 1) + "ms";
        }
        g.setFont(juce::Font(juce::FontOptions(8.5f)));
        g.setColour(isActiveDrag ? kGold : kTextMain.withAlpha(0.85f));
        g.drawText(tag, static_cast<int>(vx) - 46, static_cast<int>(vy) + 10, 92, 11, juce::Justification::centred);
    }

    // Right Zone Top: Live Goniometer / Stereo Field
    const juce::Rectangle<float> scopeZone(626.0f, 38.0f, 252.0f, 112.0f);
    g.setColour(juce::Colour(0xff0e1118));
    g.fillRoundedRectangle(scopeZone, 6.0f);
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawRoundedRectangle(scopeZone, 6.0f, 1.0f);

    const float scx = scopeZone.getCentreX();
    const float scy = scopeZone.getCentreY();
    const float sr = 42.0f;

    g.setColour(kCardBorder.withAlpha(0.55f));
    g.drawEllipse(scx - sr, scy - sr, sr * 2.0f, sr * 2.0f, 1.0f);
    g.drawLine(scx - sr, scy, scx + sr, scy, 1.0f);
    g.drawLine(scx, scy - sr, scx, scy + sr, 1.0f);

    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kTextDim);
    g.drawText("STEREO FIELD", static_cast<int>(scopeZone.getX()) + 8, static_cast<int>(scopeZone.getY()) + 4, 86, 12, juce::Justification::left);
    g.drawText("M", static_cast<int>(scx) - 8, static_cast<int>(scy - sr) - 11, 16, 10, juce::Justification::centred);
    g.drawText("L", static_cast<int>(scx - sr) - 13, static_cast<int>(scy) - 6, 12, 12, juce::Justification::centred);
    g.drawText("R", static_cast<int>(scx + sr) + 1, static_cast<int>(scy) - 6, 12, 12, juce::Justification::centred);

    for (size_t i = 0; i < scopeHistory.size(); ++i)
    {
        const float l = scopeHistory[i].first;
        const float r = scopeHistory[i].second;
        const float mid = (l + r) * 0.7071f;
        const float side = (l - r) * 0.7071f;
        const float px = scx - std::clamp(side, -1.0f, 1.0f) * sr * 0.92f;
        const float py = scy - std::clamp(mid, -1.0f, 1.0f) * sr * 0.92f;
        const float age = static_cast<float>(i + 1) / static_cast<float>(scopeHistory.size());
        g.setColour(kEmerald.withAlpha(0.15f + 0.75f * age));
        g.fillEllipse(px - 1.5f, py - 1.5f, 3.0f, 3.0f);
    }

    // Right Zone Bottom: Wet Tone Filter Mini-Plot (HPF..LPF)
    const juce::Rectangle<float> eqZone(626.0f, 156.0f, 252.0f, b.getBottom() - 166.0f);
    g.setColour(juce::Colour(0xff0e1118));
    g.fillRoundedRectangle(eqZone, 6.0f);
    g.setColour(kCardBorder.withAlpha(0.75f));
    g.drawRoundedRectangle(eqZone, 6.0f, 1.0f);

    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.setColour(kCyan);
    g.drawText("WET TONE: " + nbundle::fmtFreq(hpfHz) + " - " + nbundle::fmtFreq(lpfHz),
               static_cast<int>(eqZone.getX()) + 8, static_cast<int>(eqZone.getY()) + 4, 236, 12, juce::Justification::left);

    const auto plot = eqZone.reduced(10.0f, 6.0f).withTrimmedTop(12.0f);
    juce::Path respPath;
    constexpr int numPts = 48;
    for (int i = 0; i < numPts; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(numPts - 1);
        const float f = 20.0f * std::pow(1000.0f, norm);
        const float hpRatio = hpfHz / std::max(1.0f, f);
        const float lpRatio = f / std::max(1.0f, lpfHz);
        const float hpMag = 1.0f / std::sqrt(1.0f + std::pow(hpRatio, 4.0f));
        const float lpMag = 1.0f / std::sqrt(1.0f + std::pow(lpRatio, 4.0f));
        const float mag = hpMag * lpMag;
        const float px = plot.getX() + norm * plot.getWidth();
        const float py = plot.getBottom() - mag * plot.getHeight() * 0.85f;
        if (i == 0)
            respPath.startNewSubPath(px, py);
        else
            respPath.lineTo(px, py);
    }
    g.setColour(kCyan);
    g.strokePath(respPath, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (lowMonoHz > 25.0f)
    {
        const float lmNorm = std::clamp(std::log10(lowMonoHz / 20.0f) / 3.0f, 0.0f, 1.0f);
        const float lmX = plot.getX() + lmNorm * plot.getWidth();
        g.setColour(kEmerald.withAlpha(0.75f));
        g.drawVerticalLine(static_cast<int>(std::round(lmX)), plot.getY(), plot.getBottom());
    }
}

//==============================================================================
// NDoubleAudioProcessorEditor
//==============================================================================
NDoubleAudioProcessorEditor::NDoubleAudioProcessorEditor(NDoubleAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&lookAndFeel);

    // Header Controls
    powerBtn.getProperties().set("powerIcon", true);
    powerBtn.getProperties().set("accent", "42c288");
    addAndMakeVisible(powerBtn);
    powerAtt = std::make_unique<ButtonAttachment>(processor.getState(), NDouble::params::kPower, powerBtn);

    prevPresetBtn.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->step(-1);
    };
    addAndMakeVisible(prevPresetBtn);

    presetDisplay.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->open();
    };
    addAndMakeVisible(presetDisplay);

    nextPresetBtn.onClick = [this]
    {
        if (presetBrowser)
            presetBrowser->step(1);
    };
    addAndMakeVisible(nextPresetBtn);

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible(savePresetBtn);

    slotABtn.getProperties().set("accent", "eab354");
    slotABtn.onClick = [this]
    {
        processor.selectSlot(false);
        refreshControlStates();
    };
    addAndMakeVisible(slotABtn);

    copyABBtn.setTooltip("Copy active slot to other slot");
    copyABBtn.onClick = [this] { processor.copyActiveToInactive(); };
    addAndMakeVisible(copyABBtn);

    slotBBtn.getProperties().set("accent", "4ea8e8");
    slotBBtn.onClick = [this]
    {
        processor.selectSlot(true);
        refreshControlStates();
    };
    addAndMakeVisible(slotBBtn);

    undoBtn.onClick = [this] { processor.getUndoManager().undo(); refreshControlStates(); };
    redoBtn.onClick = [this] { processor.getUndoManager().redo(); refreshControlStates(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    killDryBtn.getProperties().set("accent", "e87b4a");
    addAndMakeVisible(killDryBtn);
    killDryAtt = std::make_unique<ButtonAttachment>(processor.getState(), NDouble::params::kKillDry, killDryBtn);

    scaleBtn.onClick = [this] { applyUiScale((scaleIndex + 1) % 4, true); };
    addAndMakeVisible(scaleBtn);

    // Upper Deck
    oledDisplay = std::make_unique<DoubleOledDisplay>(processor);
    oledDisplay->onVoiceModeClicked = [this](int idx)
    {
        nbundle::dsp::setParamPlain(processor.getState(), NDouble::params::kVoices, static_cast<float>(idx));
        refreshControlStates();
    };
    addAndMakeVisible(*oledDisplay);
    addAndMakeVisible(meterBridge);

    // Card 1: Voice Engine
    for (int i = 0; i < NDouble::params::kHarmonyModeCount; ++i)
        harmonyBox.addItem(NDouble::params::kHarmonyModeNames[static_cast<size_t>(i)], i + 1);
    harmonyBox.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(harmonyBox);
    harmonyAtt = std::make_unique<ComboBoxAttachment>(processor.getState(), NDouble::params::kHarmonyMode, harmonyBox);

    for (int i = 0; i < NDouble::params::kHarmKeyCount; ++i)
        harmKeyBox.addItem(NDouble::params::kHarmKeyNames[static_cast<size_t>(i)], i + 1);
    harmKeyBox.setJustificationType(juce::Justification::centred);
    harmKeyBox.setTooltip("Diatonic Harmonizer Key");
    addAndMakeVisible(harmKeyBox);
    harmKeyAtt = std::make_unique<ComboBoxAttachment>(processor.getState(), NDouble::params::kHarmKey, harmKeyBox);

    for (int i = 0; i < NDouble::params::kHarmScaleCount; ++i)
        harmScaleBox.addItem(NDouble::params::kHarmScaleNames[static_cast<size_t>(i)], i + 1);
    harmScaleBox.setJustificationType(juce::Justification::centred);
    harmScaleBox.setTooltip("Diatonic Harmonizer Scale");
    addAndMakeVisible(harmScaleBox);
    harmScaleAtt = std::make_unique<ComboBoxAttachment>(processor.getState(), NDouble::params::kHarmScale, harmScaleBox);

    for (int i = 0; i < NDouble::params::kVoiceModeCount; ++i)
    {
        auto& btn = voiceModeBtns[static_cast<size_t>(i)];
        btn.setButtonText(NDouble::params::kVoiceModeNames[static_cast<size_t>(i)]);
        btn.getProperties().set("accent", "eab354");
        btn.onClick = [this, i]
        {
            nbundle::dsp::setParamPlain(processor.getState(), NDouble::params::kVoices, static_cast<float>(i));
            refreshControlStates();
        };
        addAndMakeVisible(btn);
    }

    auto attachKnobRepaint = [this](juce::Slider& s, bool touchesCard2Well)
    {
        s.onValueChange = [this, &s, touchesCard2Well]
        {
            repaint(s.getBounds().expanded(22, 18));
            if (touchesCard2Well)
                repaint(juce::Rectangle<int>(524, 462, 452, 72));
        };
    };

    nbundle::configureRotary(detuneSlider, "eab354", false, 14.0);
    nbundle::configureRotary(delaySpreadSlider, "4ea8e8", false, 16.0);
    nbundle::configureRotary(preDelaySlider, "4ea8e8", false, 0.0);
    nbundle::configureRotary(modulationSlider, "c78cff", false, 28.0);
    nbundle::configureRotary(formantSpreadSlider, "e87b4a", true, 25.0);

    for (auto* s : { &detuneSlider, &delaySpreadSlider, &preDelaySlider, &modulationSlider, &formantSpreadSlider })
    {
        attachKnobRepaint(*s, false);
        addAndMakeVisible(*s);
    }

    preSyncBtn.getProperties().set("accent", "4ea8e8");
    addAndMakeVisible(preSyncBtn);
    preSyncAtt = std::make_unique<ButtonAttachment>(processor.getState(), NDouble::params::kPreSync, preSyncBtn);

    formantLockBtn.getProperties().set("accent", "eab354");
    formantLockBtn.setTooltip("PSOLA Formant-Preserving Vocal Harmony Lock");
    addAndMakeVisible(formantLockBtn);
    formantLockAtt = std::make_unique<ButtonAttachment>(processor.getState(), NDouble::params::kFormantLock, formantLockBtn);

    for (int i = 0; i < NDouble::params::kPreSyncDivCount; ++i)
        preSyncDivBox.addItem(NDouble::params::kPreSyncDivNames[static_cast<size_t>(i)], i + 1);
    preSyncDivBox.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(preSyncDivBox);
    preSyncDivAtt = std::make_unique<ComboBoxAttachment>(processor.getState(), NDouble::params::kPreSyncDiv, preSyncDivBox);

    detuneAtt        = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kDetune, detuneSlider);
    delaySpreadAtt   = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kDelaySpread, delaySpreadSlider);
    preDelayAtt      = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kPreDelay, preDelaySlider);
    modulationAtt    = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kModulation, modulationSlider);
    formantSpreadAtt = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kFormantSpread, formantSpreadSlider);

    // Card 2: Tone & Master
    nbundle::configureRotary(hpfSlider, "42b8d4", false, 120.0);
    nbundle::configureRotary(lpfSlider, "42b8d4", false, 14000.0);
    nbundle::configureRotary(lowMonoSlider, "42c288", false, 20.0);
    nbundle::configureRotary(widthSlider, "42c288", false, 120.0);
    nbundle::configureRotary(duckSlider, "e87b4a", false, 0.0);
    nbundle::configureRotary(sibGuardSlider, "e87b4a", false, 0.0);
    nbundle::configureRotary(mixSlider, "eab354", false, 42.0);
    nbundle::configureRotary(outputSlider, "eab354", true, 0.0);

    for (auto* s : { &hpfSlider, &lpfSlider, &lowMonoSlider, &widthSlider, &duckSlider, &sibGuardSlider, &mixSlider, &outputSlider })
    {
        attachKnobRepaint(*s, true);
        addAndMakeVisible(*s);
    }

    hpfAtt      = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kHpf, hpfSlider);
    lpfAtt      = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kLpf, lpfSlider);
    lowMonoAtt  = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kLowMonoFreq, lowMonoSlider);
    widthAtt    = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kWidth, widthSlider);
    duckAtt     = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kDuck, duckSlider);
    sibGuardAtt = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kSibGuard, sibGuardSlider);
    mixAtt      = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kMix, mixSlider);
    outputAtt   = std::make_unique<SliderAttachment>(processor.getState(), NDouble::params::kOutput, outputSlider);

    // Preset Browser Overlay
    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "nDouble";
    adapter.listPresets = []()
    {
        std::vector<nbundle::PresetEntry> entries;
        for (int i = 0; i < static_cast<int>(NDouble::presets::kFactoryPresets.size()); ++i)
        {
            const auto& p = NDouble::presets::kFactoryPresets[static_cast<size_t>(i)];
            nbundle::PresetEntry e;
            e.key = "factory:" + juce::String(i);
            e.name = p.name;
            e.category = p.category;
            e.factoryIndex = i;
            e.isUser = false;
            entries.push_back(std::move(e));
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

    const float savedScale = nbundle::loadSavedUiScale("nDouble", 1.0f);
    scaleIndex = nbundle::nearestScaleIndex(savedScale, kScales);
    setSize(kBaseW, kBaseH);
    applyUiScale(scaleIndex, false);
    updatePresetDisplay();
    refreshControlStates();
    startTimerHz(30);
}

NDoubleAudioProcessorEditor::~NDoubleAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File NDoubleAudioProcessorEditor::getUserPresetDir()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio")
                   .getChildFile("nDouble")
                   .getChildFile("Presets");
    dir.createDirectory();
    return dir;
}

juce::String NDoubleAudioProcessorEditor::fmtCents(double cents, bool showPlus)
{
    if (std::abs(cents) >= 100.0)
    {
        const juce::String prefix = (showPlus && cents > 0.05) ? "+" : "";
        return prefix + juce::String(cents / 100.0, 1) + " st";
    }
    const juce::String prefix = (showPlus && cents > 0.05) ? "+" : "";
    return prefix + juce::String(cents, 1) + " ct";
}

void NDoubleAudioProcessorEditor::applyUiScale(int newScaleIndex, bool persist)
{
    scaleIndex = std::clamp(newScaleIndex, 0, 3);
    scaleBtn.setButtonText(kScaleLabels[static_cast<size_t>(scaleIndex)]);
    const float s = kScales[static_cast<size_t>(scaleIndex)];
    setScaleFactor(s);
    setSize(kBaseW, kBaseH);
    if (persist)
        nbundle::saveUiScale("nDouble", s);
}

void NDoubleAudioProcessorEditor::savePresetDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Save nDouble Preset", getUserPresetDir(), "*.xml");
    juce::Component::SafePointer<NDoubleAudioProcessorEditor> safeThis(this);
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

void NDoubleAudioProcessorEditor::updatePresetDisplay()
{
    const bool isUser = currentUserPresetPath.isNotEmpty();
    presetDisplay.setContent(isUser ? "USER" : "FACTORY",
                             processor.getCurrentPresetName(),
                             processor.getCurrentPresetCategory(),
                             isUser ? nbundle::theme::kSky : nbundle::theme::kGold);
}

void NDoubleAudioProcessorEditor::refreshControlStates()
{
    auto& apvts = processor.getState();
    const int voiceMode = nbundle::dsp::loadInt(apvts, NDouble::params::kVoices, 1);
    const int harmonyMode = nbundle::dsp::loadInt(apvts, NDouble::params::kHarmonyMode, 0);
    const bool killDryOn = nbundle::dsp::loadBool(apvts, NDouble::params::kKillDry, false);
    const bool preSyncOn = nbundle::dsp::loadBool(apvts, NDouble::params::kPreSync, false);

    for (int i = 0; i < NDouble::params::kVoiceModeCount; ++i)
        voiceModeBtns[static_cast<size_t>(i)].setToggleState(i == voiceMode, juce::dontSendNotification);

    const bool diatonicOn = (harmonyMode >= 5);
    harmKeyBox.setEnabled(diatonicOn);
    harmScaleBox.setEnabled(diatonicOn);
    preDelaySlider.setEnabled(!preSyncOn);
    preSyncDivBox.setEnabled(preSyncOn);
    mixSlider.setEnabled(!killDryOn);

    slotABtn.setToggleState(!processor.isSlotBActive(), juce::dontSendNotification);
    slotBBtn.setToggleState(processor.isSlotBActive(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.getUndoManager().canUndo());
    redoBtn.setEnabled(processor.getUndoManager().canRedo());

    const bool powerOn = nbundle::dsp::loadBool(apvts, NDouble::params::kPower, true);
    if (voiceMode != lastPaintedVoiceMode || harmonyMode != lastPaintedHarmonyMode
        || killDryOn != lastPaintedKillDry || powerOn != lastPaintedPower || preSyncOn != lastPaintedPreSync)
    {
        lastPaintedVoiceMode = voiceMode;
        lastPaintedHarmonyMode = harmonyMode;
        lastPaintedKillDry = killDryOn;
        lastPaintedPower = powerOn;
        lastPaintedPreSync = preSyncOn;
        repaint(juce::Rectangle<int>(20, 424, 34, 28));
        repaint(preDelaySlider.getBounds().expanded(22, 18));
        repaint(juce::Rectangle<int>(24, 462, 466, 72));
        repaint(juce::Rectangle<int>(524, 462, 452, 72));
    }
}

void NDoubleAudioProcessorEditor::timerCallback()
{
    currentMeters = processor.getDsp().getMeterSnapshot();
    if (oledDisplay)
        oledDisplay->updateData(currentMeters);
    meterBridge.setLevels(currentMeters.inLDb, currentMeters.inRDb,
                          currentMeters.outLDb, currentMeters.outRDb,
                          currentMeters.duckGrDb, true);
    refreshControlStates();

    bool voicesChanged = (currentMeters.activeVoices != lastPaintedMeters.activeVoices);
    for (int v = 0; v < 4 && !voicesChanged; ++v)
    {
        const auto& a = currentMeters.voices[static_cast<size_t>(v)];
        const auto& b = lastPaintedMeters.voices[static_cast<size_t>(v)];
        if (a.active != b.active || std::abs(a.cents - b.cents) > 0.08f || std::abs(a.delayMs - b.delayMs) > 0.08f)
            voicesChanged = true;
    }
    if (voicesChanged)
        repaint(juce::Rectangle<int>(24, 462, 466, 72));

    const bool card2Changed = (currentMeters.vocalLockActive != lastPaintedMeters.vocalLockActive)
        || std::abs(currentMeters.duckGrDb - lastPaintedMeters.duckGrDb) > 0.08f
        || std::abs(currentMeters.sibGrDb - lastPaintedMeters.sibGrDb) > 0.08f;
    if (card2Changed)
        repaint(juce::Rectangle<int>(524, 462, 452, 72));

    if (preSyncBtn.getToggleState() && std::abs(currentMeters.preDelayMs - lastPaintedMeters.preDelayMs) > 0.08f)
        repaint(preDelaySlider.getBounds().expanded(22, 18));

    lastPaintedMeters = currentMeters;
}

void NDoubleAudioProcessorEditor::resized()
{
    // Header Bar (y=0..48)
    powerBtn.setBounds(138, 11, 28, 26);
    prevPresetBtn.setBounds(176, 11, 26, 26);
    presetDisplay.setBounds(204, 10, 260, 28);
    nextPresetBtn.setBounds(466, 11, 26, 26);
    savePresetBtn.setBounds(498, 11, 48, 26);

    slotABtn.setBounds(560, 11, 26, 26);
    copyABBtn.setBounds(588, 11, 22, 26);
    slotBBtn.setBounds(612, 11, 26, 26);
    undoBtn.setBounds(650, 11, 46, 26);
    redoBtn.setBounds(698, 11, 46, 26);

    killDryBtn.setBounds(838, 11, 76, 26);
    scaleBtn.setBounds(932, 11, 56, 26);

    // Upper Deck (y=56..276)
    if (oledDisplay)
        oledDisplay->setBounds(12, 56, 890, 220);
    meterBridge.setBounds(910, 56, 78, 220);

    auto placeKnob = [](juce::Slider& s, int cx, int y, int size)
    {
        s.setBounds(cx - size / 2, y, size, size);
    };

    // Card 1: Voice Engine (x=12..502, y=286..548)
    harmonyBox.setBounds(192, 294, 114, 22);
    voiceModeBtns[0].setBounds(322, 294, 80, 22);
    voiceModeBtns[1].setBounds(406, 294, 80, 22);

    const int voiceCx[5] = { 66, 160, 254, 348, 442 };
    placeKnob(detuneSlider,        voiceCx[0], 352, 54);
    placeKnob(delaySpreadSlider,   voiceCx[1], 352, 54);
    placeKnob(preDelaySlider,      voiceCx[2], 352, 54);
    placeKnob(modulationSlider,    voiceCx[3], 352, 54);
    placeKnob(formantSpreadSlider, voiceCx[4], 352, 54);

    harmKeyBox.setBounds(52, 428, 48, 20);
    harmScaleBox.setBounds(104, 428, 92, 20);
    preSyncBtn.setBounds(212, 428, 42, 20);
    preSyncDivBox.setBounds(258, 428, 66, 20);
    formantLockBtn.setBounds(390, 428, 100, 20);

    // Card 2: Tone & Master (x=512..988, y=286..548)
    const int toneCx[8] = { 547, 605, 663, 721, 779, 837, 895, 953 };
    placeKnob(hpfSlider,      toneCx[0], 358, 44);
    placeKnob(lpfSlider,      toneCx[1], 358, 44);
    placeKnob(lowMonoSlider,  toneCx[2], 358, 44);
    placeKnob(widthSlider,    toneCx[3], 358, 44);
    placeKnob(duckSlider,     toneCx[4], 358, 44);
    placeKnob(sibGuardSlider, toneCx[5], 358, 44);
    placeKnob(mixSlider,      toneCx[6], 358, 44);
    placeKnob(outputSlider,   toneCx[7], 358, 44);

    if (presetBrowser)
        presetBrowser->setBounds(0, 0, kBaseW, kBaseH);
}

void NDoubleAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace nbundle::theme;
    g.fillAll(kBgObsidian);

    // Header background
    g.setColour(kBgHeader);
    g.fillRect(0, 0, kBaseW, 48);
    g.setColour(kCardBorder);
    g.drawHorizontalLine(47, 0.0f, static_cast<float>(kBaseW));

    drawBrandBadge(g, { 12, 4, 118, 40 }, "nDouble", "VOCAL DOUBLER");

    // Cards
    nbundle::drawCard(g, { 12,  286, 490, 262 }, "VOICE ENGINE",  kGold);
    nbundle::drawCard(g, { 512, 286, 476, 262 }, "TONE & MASTER", kEmerald);

    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(kTextMuted);
    g.drawText("HARMONY", 128, 294, 60, 22, juce::Justification::centredRight);
    g.setColour(harmKeyBox.isEnabled() ? kGold : kTextDim);
    g.drawText("KEY", 22, 428, 26, 20, juce::Justification::centredRight);

    // Card 1 Knob Readouts
    nbundle::drawKnobReadout(g, detuneSlider,        "DETUNE",     fmtCents(detuneSlider.getValue()));
    nbundle::drawKnobReadout(g, delaySpreadSlider,   "SPREAD",     nbundle::fmtMs(delaySpreadSlider.getValue()));
    const double preDelayVal = preSyncBtn.getToggleState()
        ? static_cast<double>(currentMeters.preDelayMs)
        : preDelaySlider.getValue();
    nbundle::drawKnobReadout(g, preDelaySlider,      "PRE-DELAY",  nbundle::fmtMs(preDelayVal));
    nbundle::drawKnobReadout(g, modulationSlider,    "MODULATION", nbundle::fmtPct(modulationSlider.getValue()));
    const double formVal = formantSpreadSlider.getValue();
    const juce::String formStr = (formVal > 0.5 ? "+" : "") + juce::String(static_cast<int>(std::round(formVal))) + "%";
    nbundle::drawKnobReadout(g, formantSpreadSlider, "FORMANT",    formStr);

    // Card 2 Knob Readouts
    nbundle::drawKnobReadout(g, hpfSlider,      "HPF",       nbundle::fmtFreq(hpfSlider.getValue()));
    nbundle::drawKnobReadout(g, lpfSlider,      "LPF",       nbundle::fmtFreq(lpfSlider.getValue()));
    const double lowMonoVal = lowMonoSlider.getValue();
    nbundle::drawKnobReadout(g, lowMonoSlider,  "LOW MONO",  lowMonoVal > 25.0 ? nbundle::fmtFreq(lowMonoVal) : "OFF");
    nbundle::drawKnobReadout(g, widthSlider,    "WIDTH",     nbundle::fmtPct(widthSlider.getValue()));
    nbundle::drawKnobReadout(g, duckSlider,     "DUCK",      nbundle::fmtPct(duckSlider.getValue()));
    nbundle::drawKnobReadout(g, sibGuardSlider, "SIB GUARD", nbundle::fmtPct(sibGuardSlider.getValue()));
    nbundle::drawKnobReadout(g, mixSlider,      "MIX",       nbundle::fmtPct(mixSlider.getValue()));
    nbundle::drawKnobReadout(g, outputSlider,   "OUTPUT",    nbundle::fmtDb(outputSlider.getValue()));

    // Card 1 Lower Info Well: Per-Voice Telemetry
    {
        const juce::Rectangle<int> well(24, 462, 466, 72);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(well.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(well.toFloat().reduced(0.5f), 5.0f, 1.0f);

        constexpr std::array<const char*, 4> kNames { "L1", "R1", "L2", "R2" };
        const std::array<juce::Colour, 4> kCols { kSky, kGold, kModAccent, kCoral };
        const int colW = well.getWidth() / 4;

        for (int v = 0; v < 4; ++v)
        {
            const auto& vt = currentMeters.voices[static_cast<size_t>(v)];
            const juce::Rectangle<int> cell(well.getX() + v * colW + 6, well.getY() + 8, colW - 12, well.getHeight() - 16);
            const float alpha = vt.active ? 1.0f : 0.30f;

            g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
            g.setColour(kCols[static_cast<size_t>(v)].withAlpha(alpha));
            g.drawText(kNames[static_cast<size_t>(v)], cell.getX(), cell.getY(), cell.getWidth(), 14, juce::Justification::centred);

            g.setFont(juce::Font(juce::FontOptions(9.5f)));
            g.setColour(kTextMain.withAlpha(alpha));
            const juce::String line1 = vt.active ? fmtCents(vt.cents, true) : "MUTED";
            const juce::String line2 = vt.active ? (juce::String(vt.delayMs, 1) + " ms") : "--";
            g.drawText(line1, cell.getX(), cell.getY() + 18, cell.getWidth(), 14, juce::Justification::centred);
            g.setColour(kTextMuted.withAlpha(alpha));
            g.drawText(line2, cell.getX(), cell.getY() + 34, cell.getWidth(), 14, juce::Justification::centred);
        }
    }

    // Card 2 Lower Info Well: Tone & Master Summary
    {
        const juce::Rectangle<int> well(524, 462, 452, 72);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(well.toFloat(), 5.0f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(well.toFloat().reduced(0.5f), 5.0f, 1.0f);

        const bool killDryOn = killDryBtn.getToggleState();
        const bool powerOn = powerBtn.getToggleState();

        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(kCyan);
        const juce::String lmTag = (lowMonoVal > 25.0) ? nbundle::fmtFreq(lowMonoVal) : "OFF";
        g.drawText("WET: " + nbundle::fmtFreq(hpfSlider.getValue()) + "-" + nbundle::fmtFreq(lpfSlider.getValue())
                       + "  |  MONO<" + lmTag
                       + "  |  DUCK: " + juce::String(currentMeters.duckGrDb, 1) + "dB"
                       + "  |  SIB: " + juce::String(currentMeters.sibGrDb, 1) + "dB",
                   well.getX() + 14, well.getY() + 12, well.getWidth() - 28, 16, juce::Justification::centredLeft);

        g.setColour(killDryOn ? kCoral : kTextMain);
        g.drawText(killDryOn ? "ROUTING: 100% WET (KILL DRY ACTIVE)"
                             : ("ROUTING: DRY + " + nbundle::fmtPct(mixSlider.getValue()) + " DOUBLED WET"),
                   well.getX() + 14, well.getY() + 30, well.getWidth() - 28, 16, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(9.5f)));
        g.setColour(powerOn ? kEmerald : kRedAlert);
        const juce::String lockTag = currentMeters.vocalLockActive ? "  |  PSOLA LOCK" : "  |  WSOLA";
        const juce::String keyTag = harmKeyBox.isEnabled()
            ? (" (" + harmKeyBox.getText() + " " + harmScaleBox.getText() + ")")
            : "";
        g.drawText(powerOn ? ("ENGINE: ACTIVE  |  HARMONY: " + harmonyBox.getText() + keyTag + lockTag)
                           : "ENGINE: BYPASSED",
                   well.getX() + 14, well.getY() + 48, well.getWidth() - 28, 14, juce::Justification::centredLeft);
    }
}

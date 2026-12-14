#include "Panels.h"

#include "Theme.h"

using namespace NDuck::theme;
namespace P = NDuck::params;

PhasePanel::PhasePanel(NDuckAudioProcessor& p)
    : processor(p)
    , channelButtons(p.getState(), P::channelMode, { "STEREO", "MID", "SIDE" }, 3)
    , deltaButton(p.getState(), P::delta, "DELTA")
    , monoButton(p.getState(), P::bassMono, "BASS MONO")
    , monoFreqSlider(p.getState(), P::bassMonoFreq, "Below", 42, 52)
    , splitButtons(p.getState(), P::splitMode, { "FULL", "SPLIT" }, 3)
    , splitFreqSlider(p.getState(), P::splitFreq, "Freq", 36, 52)
    , highDepthSlider(p.getState(), P::highDepth, "Hi Depth", 56, 48)
    , thresholdSlider(p.getState(), P::threshold, "Thresh", 46, 52)
    , holdSlider(p.getState(), P::hold, "Hold", 34, 48)
    , lookaheadSlider(p.getState(), P::lookahead, "Look", 36, 48)
    , scFreqSlider(p.getState(), P::scFreq, "SC Hz", 42, 52)
    , scQSlider(p.getState(), P::scQ, "Q", 16, 36)
    , scListenButton(p.getState(), P::scListen, "SC LISTEN")
{
    channelButtons.getButton(0).setTooltip("Duck both Left and Right equally (Stereo)");
    channelButtons.getButton(1).setTooltip("Duck Mid (center) only - keeps wide stereo pads & ambience untouched");
    channelButtons.getButton(2).setTooltip("Duck Side (stereo width) only - keeps center mono punch untouched");
    deltaButton.setTooltip("Delta audition: listen to the exact audio carved out by the ducking curve (latency-aligned)");
    monoButton.setTooltip("Make everything below the frequency mono - keeps the low end tight and centred");
    splitButtons.getButton(0).setTooltip("Full-band ducking");
    splitButtons.getButton(1).setTooltip("2-Band Split ducking (LR4 crossover): Low band ducks by Depth, High band ducks by Hi Depth");
    splitFreqSlider.getSlider().setTooltip("2-Band Split crossover frequency (40 - 2000 Hz)");
    highDepthSlider.getSlider().setTooltip("High-band ducking depth in Split mode (0% keeps highs continuous)");

    thresholdSlider.getSlider().setTooltip("Audio trigger threshold (dB)");
    holdSlider.getSlider().setTooltip("Minimum hold time before Audio trigger can re-fire (ms)");
    lookaheadSlider.getSlider().setTooltip("Audio trigger lookahead (0 - 15 ms, PDC compensated) so ducking starts before the transient hits");
    scFilterBox.addItemList({ "SC Off", "SC LP", "SC BP", "SC HP" }, 1);
    scFilterBox.setTooltip("Sidechain detector filter type");
    scFilterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.getState(), P::scFilter, scFilterBox);
    scFreqSlider.getSlider().setTooltip("Sidechain detector filter frequency");
    scQSlider.getSlider().setTooltip("Sidechain detector filter resonance (Q)");
    scListenButton.setTooltip("Audition the filtered sidechain trigger signal");

    for (auto* c : std::initializer_list<juce::Component*> {
            &channelButtons, &deltaButton, &monoButton, &monoFreqSlider,
            &splitButtons, &splitFreqSlider, &highDepthSlider })
        addAndMakeVisible(*c);

    for (auto* c : std::initializer_list<juce::Component*> {
            &thresholdSlider, &holdSlider, &lookaheadSlider,
            &scFilterBox, &scFreqSlider, &scQSlider, &scListenButton })
        addChildComponent(*c);

    updateContextualVisibility();
}

void PhasePanel::resized()
{
    const int half = getWidth() / 2;
    clashArea = { 0, 0, half - 16, 56 };
    corrArea = { 0, 70, half - 16, 56 };
    footerLeftArea = { 0, 132, half - 16, 18 };

    const int x = half + 8;
    const int w = getWidth() - x;

    // Row 0: STEREO|MID|SIDE, DELTA, BASS MONO, Below freq
    channelButtons.setBounds(x, 0, 166, 24);
    deltaButton.setBounds(x + 174, 0, 58, 24);
    monoButton.setBounds(x + 242, 0, 96, 24);
    monoFreqSlider.setBounds(x + 346, 0, w - 346, 24);

    // Row 1: FULL|SPLIT, Split Freq, High Depth
    splitButtons.setBounds(x, 34, 114, 24);
    splitFreqSlider.setBounds(x + 124, 34, 216, 24);
    highDepthSlider.setBounds(x + 348, 34, w - 348, 24);

    // Row 2-3 (AUDIO mode only): Threshold, Hold, Lookahead / SC Filter, SC Freq, SC Q, SC Listen
    thresholdSlider.setBounds(x, 68, 186, 24);
    holdSlider.setBounds(x + 194, 68, 180, 24);
    lookaheadSlider.setBounds(x + 382, 68, w - 382, 24);

    scFilterBox.setBounds(x, 100, 96, 24);
    scFreqSlider.setBounds(x + 104, 100, 204, 24);
    scQSlider.setBounds(x + 316, 100, 165, 24);
    scListenButton.setBounds(x + 489, 100, w - 489, 24);

    messageArea = { x, 72, w, 38 };
    footnoteArea = { x, 132, w, 18 };
}

void PhasePanel::updateContextualVisibility()
{
    const int triggerMode = juce::roundToInt(processor.getParam(P::mode));
    const bool audioMode = triggerMode == static_cast<int>(P::TriggerMode::audio);
    const bool splitOn = processor.getParam(P::splitMode) > 0.5f;
    const int scFilt = juce::roundToInt(processor.getParam(P::scFilter));

    if (triggerMode != lastTriggerMode)
    {
        lastTriggerMode = triggerMode;
        for (auto* c : std::initializer_list<juce::Component*> {
                &thresholdSlider, &holdSlider, &lookaheadSlider,
                &scFilterBox, &scFreqSlider, &scQSlider, &scListenButton })
            c->setVisible(audioMode);
        repaint();
    }

    if (splitOn != lastSplitOn || lastSplitOn == false)
    {
        lastSplitOn = splitOn;
        splitFreqSlider.setEnabled(splitOn);
        highDepthSlider.setEnabled(splitOn);
    }

    if (scFilt != lastScFilter)
    {
        lastScFilter = scFilt;
        const bool filterOn = scFilt != static_cast<int>(P::ScFilterType::off);
        scFreqSlider.setEnabled(filterOn);
        scQSlider.setEnabled(filterOn);
    }
}

void PhasePanel::refresh()
{
    updateContextualVisibility();
    stats = processor.getAnalysis().getPhaseStats();
    repaint(clashArea);
    repaint(corrArea.expanded(2));
    repaint(footerLeftArea);
    repaint(footnoteArea);
}

void PhasePanel::paint(juce::Graphics& g)
{
    // Clash status ------------------------------------------------------------------------
    juce::String title, detail;
    juce::Colour colour;
    const auto ducked = juce::String(juce::roundToInt(stats.duckedDb)) + " dB";

    if (!stats.sidechainPresent)
    {
        title = "NO KICK";
        detail = "Route your kick to the sidechain input to see it behind the curve";
        colour = textDim;
    }
    else if (stats.correlation < -0.3f)
    {
        title = "PHASE CLASH";
        detail = "Bass works against the kick - press MATCH or turn ROTATE";
        colour = bad;
    }
    else if (stats.overlapDb > -6.0f)
    {
        title = "HIGH CLASH";
        detail = "Bass is as loud as the kick while it hits (ducked " + ducked + ") - more depth or a longer curve";
        colour = bad.interpolatedWith(warn, 0.5f);
    }
    else if (stats.overlapDb > -15.0f)
    {
        title = "MEDIUM CLASH";
        detail = "Some overlap under the kick (ducked " + ducked + ")";
        colour = warn;
    }
    else
    {
        title = "LOW CLASH";
        detail = "Small overlap, no phase issue (ducked " + ducked + ")";
        colour = good;
    }

    const auto box = clashArea.toFloat();
    g.setColour(lift(juce::Colour::fromRGB(26, 29, 34)));
    g.fillRoundedRectangle(box, 4.0f);
    drawOutline(g, box, 4.0f);
    g.setFont(font(16.0f, juce::Font::bold));
    g.setColour(colour);
    g.drawText(title, box.reduced(12.0f, 6.0f).withHeight(22.0f), juce::Justification::centredLeft);
    g.setFont(font(11.0f));
    g.setColour(textDim);
    g.drawText(detail, box.reduced(12.0f, 6.0f).withTrimmedTop(24.0f), juce::Justification::centredLeft);

    // Correlation meter: 30 segments from -1 to +1 ----------------------------------------
    auto row = corrArea.toFloat();
    g.setFont(font(10.5f, juce::Font::bold));
    g.setColour(text.withAlpha(0.8f));
    g.drawText("CORR", row.withWidth(44.0f).withHeight(16.0f), juce::Justification::centredLeft);
    g.setColour(stats.correlation >= 0.0f ? good : bad);
    g.drawText(juce::String(stats.correlation, 2), row.withWidth(44.0f).withY(row.getY() + 18.0f).withHeight(16.0f), juce::Justification::centredLeft);

    auto meter = juce::Rectangle<float>(row.getX() + 52.0f, row.getY(), row.getWidth() - 200.0f, 22.0f);
    constexpr int segments = 30;
    const float segmentWidth = meter.getWidth() / segments;
    const int lit = juce::roundToInt((stats.correlation + 1.0f) * 0.5f * segments);
    for (int i = 0; i < segments; ++i)
    {
        const float position = static_cast<float>(i) / (segments - 1);
        const auto segmentColour = position < 0.5f ? bad.interpolatedWith(warn, position * 2.0f) : warn.interpolatedWith(good, (position - 0.5f) * 2.0f);
        const bool on = stats.correlation >= 0.0f ? (i >= segments / 2 && i < lit) : (i < segments / 2 && i >= lit);
        g.setColour(segmentColour.withAlpha(on ? 1.0f : 0.15f));
        g.fillRect(meter.getX() + static_cast<float>(i) * segmentWidth + 1.0f, meter.getY(), segmentWidth - 2.0f, meter.getHeight());
    }

    g.setFont(font(9.5f));
    g.setColour(textDim);
    for (const auto& [value, label] : { std::pair { 0.0f, "-1" }, std::pair { 0.25f, "-.5" }, std::pair { 0.5f, "0" }, std::pair { 0.75f, ".5" }, std::pair { 1.0f, "+1" } })
        g.drawText(label, juce::Rectangle<float>(meter.getX() + value * meter.getWidth() - 12.0f, meter.getBottom() + 3.0f, 24.0f, 12.0f), juce::Justification::centred);

    const auto levelArea = juce::Rectangle<float>(meter.getRight() + 12.0f, row.getY(), 136.0f, 40.0f);
    g.setFont(font(10.0f));
    g.setColour(textDim);
    g.drawText("TRACK vs KICK (< 1.5 kHz)", levelArea.withHeight(14.0f), juce::Justification::centredRight);
    g.setFont(font(18.0f, juce::Font::bold));
    g.setColour(stats.sidechainPresent ? good : textDim);
    g.drawText(stats.sidechainPresent ? juce::String(juce::roundToInt(stats.trackVsScDb)) + " dB" : "--", levelArea.withTrimmedTop(14.0f), juce::Justification::centredRight);

    // Footer left: latency / PDC status
    const int pdcSamples = processor.getLatencySamples();
    const juce::String pdcText = pdcSamples > 0
        ? "PDC: " + juce::String(processor.getParam(P::lookahead), 1) + " ms (" + juce::String(pdcSamples) + " spls)"
        : "Latency-free (0 spls)  |  LR4 Split & Allpass Phase";
    g.setFont(font(10.0f));
    g.setColour(pdcSamples > 0 ? accent : textDim);
    g.drawText(pdcText, footerLeftArea, juce::Justification::centredLeft);

    // Right side status / Phase Match message (when not in AUDIO mode) ----------------------
    const bool audioMode = lastTriggerMode == static_cast<int>(P::TriggerMode::audio);
    if (!audioMode)
    {
        g.setFont(font(11.5f));
        g.setColour(text.withAlpha(0.85f));
        g.drawFittedText(message, messageArea, juce::Justification::topLeft, 2);

        const juce::String modeHint = lastTriggerMode == static_cast<int>(P::TriggerMode::midi)
            ? "MIDI trigger: curve fires sample-accurately on incoming Note-On events."
            : "SYNC trigger: locked to host grid. Use OFFSET to shift cycle phase, SPLIT for 2-band ducking.";
        g.setFont(font(10.0f));
        g.setColour(textDim);
        g.drawText(modeHint, footnoteArea, juce::Justification::centredLeft);
    }
    else
    {
        g.setFont(font(10.0f));
        g.setColour(textDim);
        g.drawFittedText(message, footnoteArea, juce::Justification::centredLeft, 1);
    }
}

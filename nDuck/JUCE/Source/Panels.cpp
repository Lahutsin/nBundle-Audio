#include "Panels.h"

#include "Theme.h"

using namespace NDuck::theme;
namespace P = NDuck::params;

PhasePanel::PhasePanel(NDuckAudioProcessor& p)
    : processor(p)
    , monoButton(p.getState(), P::bassMono, "BASS MONO")
    , monoFreqSlider(p.getState(), P::bassMonoFreq, "Below", 50, 60)
{
    monoButton.setTooltip("Make everything below the frequency mono - keeps the low end tight and centred");
    addAndMakeVisible(monoButton);
    addAndMakeVisible(monoFreqSlider);
}

void PhasePanel::resized()
{
    const int half = getWidth() / 2;
    clashArea = { 0, 0, half - 16, 56 };
    corrArea = { 0, 70, half - 16, 56 };

    const int x = half + 8;
    const int w = getWidth() - x;
    monoButton.setBounds(x, 0, 110, 26);
    monoFreqSlider.setBounds(x + 122, 1, w - 122, 24);
    messageArea = { x, 40, w, 36 };
}

void PhasePanel::refresh()
{
    stats = processor.getAnalysis().getPhaseStats();
    repaint(clashArea);
    repaint(corrArea.expanded(2));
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

    // Phase Match message -------------------------------------------------------------------
    g.setFont(font(11.5f));
    g.setColour(text.withAlpha(0.85f));
    g.drawFittedText(message, messageArea, juce::Justification::topLeft, 2);

    g.setFont(font(10.5f));
    g.setColour(textDim);
    g.drawText("Latency-free: rotation is an allpass, Bass Mono a Linkwitz-Riley split. MATCH includes the Bass Mono phase shift.",
               juce::Rectangle<int>(getWidth() / 2 + 8, 104, getWidth() / 2 - 8, 16), juce::Justification::centredLeft);
}

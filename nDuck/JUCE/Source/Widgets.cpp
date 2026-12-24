#include "Widgets.h"

#include <cmath>
#include "Theme.h"

using namespace NDuck::theme;

namespace
{
void setupDoubleClickReset(juce::Slider& slider, juce::RangedAudioParameter& param)
{
    slider.setDoubleClickReturnValue(true, param.convertFrom0to1(param.getDefaultValue()));
    slider.setPopupMenuEnabled(false);
    slider.textFromValueFunction = [&param] (double value) { return formatParameterValue(param, value); };
    if (param.getLabel().isNotEmpty())
        slider.getProperties().set("unit", param.getLabel());
}
} // namespace

juce::String formatParameterValue(juce::RangedAudioParameter& param, double value)
{
    const auto label = param.getLabel();

    if (dynamic_cast<juce::AudioParameterChoice*>(&param) != nullptr)
        return param.getText(param.convertTo0to1(static_cast<float>(value)), 32);

    const double interval = static_cast<double>(param.getNormalisableRange().interval);
    int decimals = interval >= 1.0 ? 0 : (interval >= 0.1 ? 1 : 2);
    if (label == "Hz" && value >= 1000.0)
    {
        const double k = std::round(value / 100.0) / 10.0;
        return juce::String(k, k >= 10.0 ? 0 : 1) + " kHz";
    }
    if (label == "Hz")
        decimals = 0;

    const double scale = std::pow(10.0, decimals);
    double rounded = std::round(value * scale) / scale;
    if (rounded == 0.0)
        rounded = 0.0; // turns -0 into 0

    auto text = juce::String(rounded, decimals);
    return label.isNotEmpty() ? (label == juce::String::fromUTF8("\xc2\xb0") ? text + label : text + " " + label) : text;
}

//==============================================================================
NDuckLookAndFeel::NDuckLookAndFeel() = default;

juce::Font NDuckLookAndFeel::getTextButtonFont(juce::TextButton& button, int buttonHeight)
{
    const auto label = button.getButtonText();
    if (label == "<" || label == ">")
        return font(static_cast<float>(buttonHeight) * 0.64f, juce::Font::bold);
    if (label.length() == 1)
        return font(static_cast<float>(buttonHeight) * 0.56f, juce::Font::bold);
    return font(juce::jmin(11.6f, static_cast<float>(buttonHeight) * 0.46f), juce::Font::bold);
}

juce::Font NDuckLookAndFeel::getComboBoxFont(juce::ComboBox& box)
{
    return font(juce::jmin(13.0f, static_cast<float>(box.getHeight()) * 0.52f), juce::Font::bold);
}

juce::Font NDuckLookAndFeel::getPopupMenuFont()
{
    return font(13.0f);
}

//==============================================================================
Knob::Knob(juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& captionText)
    : caption(captionText)
    , attachment(state, paramId, slider)
{
    auto* param = state.getParameter(paramId);
    nbundle::configureRotary(slider, "eab354", false, param->convertFrom0to1(param->getDefaultValue()));
    slider.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setMouseDragSensitivity(220);
    setupDoubleClickReset(slider, *param);
    slider.setTooltip(caption + " - double-click to reset, right-click to type value");
    slider.onValueChange = [this] { repaint(); };
    slider.onDragStart = [this] { repaint(); };
    slider.onDragEnd = [this] { repaint(); };
    addAndMakeVisible(slider);
}

void Knob::resized()
{
    auto area = getLocalBounds();
    area.removeFromBottom(28);
    slider.setBounds(area);
}

void Knob::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    auto textArea = area.removeFromBottom(28.0f);
    const float alpha = isEnabled() ? 1.0f : 0.35f;

    drawShadowedText(g, caption.toUpperCase(), textArea.removeFromTop(13.0f), juce::Justification::centred,
                     font(10.0f, juce::Font::bold), text.withAlpha(0.9f * alpha));

    const bool dragging = slider.isMouseButtonDown();
    g.setColour((dragging ? accentBright : textDim).withMultipliedAlpha(alpha));
    g.setFont(nbundle::theme::makeMonoFont(10.5f, dragging));
    g.drawFittedText(slider.getTextFromValue(slider.getValue()), textArea.toNearestInt(), juce::Justification::centredTop, 1);
}

//==============================================================================
LabeledSlider::LabeledSlider(juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& captionText,
                             int captionW, int valueW)
    : caption(captionText), captionWidth(captionW), valueWidth(valueW)
    , attachment(state, paramId, slider)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    setupDoubleClickReset(slider, *state.getParameter(paramId));
    slider.getProperties().set("nbTyped", true);
    nbundle::detail::RightClickNumericListener::instance().attachTo(slider);
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible(slider);
}

void LabeledSlider::resized()
{
    slider.setBounds(getLocalBounds().withTrimmedLeft(captionWidth).withTrimmedRight(valueWidth + 6));
}

void LabeledSlider::paint(juce::Graphics& g)
{
    const float alpha = isEnabled() ? 1.0f : 0.35f;
    const auto bounds = getLocalBounds().toFloat();
    g.setFont(font(10.5f, juce::Font::bold));
    g.setColour(text.withAlpha(0.85f * alpha));
    g.drawText(caption.toUpperCase(), bounds.withWidth(static_cast<float>(captionWidth)), juce::Justification::centredLeft);
    g.setColour(text.withAlpha(alpha));
    g.setFont(nbundle::theme::makeMonoFont(10.8f, true));
    g.drawText(slider.getTextFromValue(slider.getValue()), bounds.withLeft(bounds.getRight() - static_cast<float>(valueWidth)),
               juce::Justification::centredRight);
}

//==============================================================================
ParamToggle::ParamToggle(juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& buttonText)
    : juce::TextButton(buttonText)
    , attachment(state, paramId, *this)
{
    setClickingTogglesState(true);
}

//==============================================================================
ChoiceButtons::ChoiceButtons(juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::StringArray& labels, int buttonGap)
    : gap(buttonGap)
{
    for (int i = 0; i < labels.size(); ++i)
    {
        auto button = std::make_unique<juce::TextButton>(labels[i]);
        button->setClickingTogglesState(false);
        button->onClick = [this, i] { attachment->setValueAsCompleteGesture(static_cast<float>(i)); };
        addAndMakeVisible(*button);
        buttons.push_back(std::move(button));
    }

    attachment = std::make_unique<juce::ParameterAttachment>(*state.getParameter(paramId), [this] (float value) { update(juce::roundToInt(value)); });
    attachment->sendInitialUpdate();
}

void ChoiceButtons::update(int index)
{
    selected = index;
    for (size_t i = 0; i < buttons.size(); ++i)
        buttons[i]->setToggleState(static_cast<int>(i) == index, juce::dontSendNotification);

    if (onChange)
        onChange(index);
}

void ChoiceButtons::resized()
{
    const int count = static_cast<int>(buttons.size());
    if (count == 0)
        return;

    const int width = (getWidth() - gap * (count - 1)) / count;
    for (int i = 0; i < count; ++i)
        buttons[static_cast<size_t>(i)]->setBounds(i * (width + gap), 0, i == count - 1 ? getWidth() - i * (width + gap) : width, getHeight());
}

//==============================================================================
void PowerButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto bounds = getLocalBounds().toFloat().reduced(0.6f);
    const bool on = getToggleState();
    auto fill = on ? accent : section;
    fill = fill.interpolatedWith(juce::Colours::white, (down ? 0.18f : (highlighted ? 0.08f : 0.0f)) * 0.12f);
    g.setColour(fill);
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(outlineDark);
    g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

    const auto centre = bounds.getCentre();
    const float r = bounds.getHeight() * 0.27f;
    juce::Path icon;
    icon.addCentredArc(centre.x, centre.y, r, r, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
    icon.startNewSubPath(centre.x, centre.y - r - 1.5f);
    icon.lineTo(centre.x, centre.y - 1.0f);
    g.setColour(on ? juce::Colour::fromRGB(25, 22, 18) : textDim);
    g.strokePath(icon, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
void DuckMeter::setGain(float currentGain, float peakGain)
{
    const float peakDb = juce::Decibels::gainToDecibels(peakGain, -60.0f);

    if (peakDb <= peakHoldDb)
    {
        peakHoldDb = peakDb;
        holdFrames = 30;
    }
    else if (--holdFrames < 0)
    {
        peakHoldDb = juce::jmin(peakDb, peakHoldDb + 1.5f);
    }

    peakHoldDb = juce::jmin(0.0f, peakHoldDb);
    current = currentGain;
    repaint();
}

void DuckMeter::paint(juce::Graphics& g)
{
    constexpr float rangeDb = 36.0f;
    auto area = getLocalBounds().toFloat();
    auto readout = area.removeFromBottom(18.0f);
    area = area.reduced(0.0f, 6.0f);
    auto bar = area.withSizeKeepingCentre(14.0f, area.getHeight()).translated(-10.0f, 0.0f);
    auto scale = area.withLeft(bar.getRight() + 4.0f);

    g.setColour(glass);
    g.fillRoundedRectangle(bar, 3.0f);
    drawOutline(g, bar, 3.0f);

    const auto dbToY = [&bar] (float db) { return bar.getY() + juce::jlimit(0.0f, 1.0f, -db / rangeDb) * bar.getHeight(); };

    const float currentDb = juce::Decibels::gainToDecibels(current, -60.0f);
    g.setColour(accent);
    g.fillRect(bar.reduced(2.0f).withBottom(dbToY(currentDb)));
    g.setColour(accentBright);
    g.fillRect(juce::Rectangle<float>(bar.getX() + 2.0f, dbToY(peakHoldDb) - 1.0f, bar.getWidth() - 4.0f, 2.0f));

    g.setFont(font(8.5f));
    for (const float db : { 0.0f, -6.0f, -12.0f, -24.0f, -36.0f })
    {
        g.setColour(textDim);
        g.drawText(juce::String(juce::roundToInt(db)), juce::Rectangle<float>(scale.getX(), dbToY(db) - 5.0f, scale.getWidth(), 10.0f),
                   juce::Justification::centredLeft);
    }

    const auto value = peakHoldDb <= -59.0f ? juce::String::fromUTF8("-\xe2\x88\x9e") : juce::String(peakHoldDb, 1);
    drawShadowedText(g, value + " dB", readout, juce::Justification::centred, font(10.5f, juce::Font::bold), text);
}

//==============================================================================
void Led::decay()
{
    if (level <= 0.0f)
        return;

    level *= 0.75f;
    if (level < 0.02f)
        level = 0.0f;
    repaint();
}

void Led::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced(1.0f);
    g.setColour(glass);
    g.fillEllipse(area);
    g.setColour(accentBright.withAlpha(0.15f + 0.85f * level));
    g.fillEllipse(area.reduced(1.5f));
    drawOutline(g, area, area.getWidth() * 0.5f);
}

//==============================================================================
ShapeButton::ShapeButton(const juce::String& name, std::function<float(float)> shapeFn)
    : juce::Button(name), shape(std::move(shapeFn))
{
    setTooltip(name);
}

void ShapeButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto bounds = getLocalBounds().toFloat().reduced(0.6f);
    g.setColour(lift(juce::Colour::fromRGB(26, 29, 34)).interpolatedWith(juce::Colours::white, down ? 0.06f : (highlighted ? 0.03f : 0.0f)));
    g.fillRoundedRectangle(bounds, 4.0f);
    drawOutline(g, bounds, 4.0f);

    const auto plot = bounds.reduced(9.0f, 8.0f);
    juce::Path path;
    constexpr int steps = 96;
    for (int i = 0; i <= steps; ++i)
    {
        const float x = static_cast<float>(i) / steps;
        const auto p = juce::Point<float>(plot.getX() + x * plot.getWidth(), plot.getBottom() - shape(x) * plot.getHeight());
        if (i == 0) path.startNewSubPath(p); else path.lineTo(p);
    }

    g.setColour(highlighted ? accentBright : accent);
    g.strokePath(path, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

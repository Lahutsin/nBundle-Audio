#include "Widgets.h"

#include <cmath>
#include "Theme.h"

using namespace NDuck::theme;

namespace
{
juce::Point<float> pointOnCircle(juce::Point<float> centre, float angle, float radius)
{
    // JUCE rotary angles are measured clockwise from 12 o'clock.
    return { centre.x + std::sin(angle) * radius, centre.y - std::cos(angle) * radius };
}

void setupDoubleClickReset(juce::Slider& slider, juce::RangedAudioParameter& param)
{
    slider.setDoubleClickReturnValue(true, param.convertFrom0to1(param.getDefaultValue()));
    slider.setPopupMenuEnabled(false);
    slider.textFromValueFunction = [&param] (double value) { return formatParameterValue(param, value); };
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
NDuckLookAndFeel::NDuckLookAndFeel()
{
    setColour(juce::Slider::thumbColourId, juce::Colours::transparentBlack);
    setColour(juce::TextButton::buttonColourId, section);
    setColour(juce::TextButton::textColourOffId, text);
    setColour(juce::TextButton::textColourOnId, juce::Colour::fromRGB(25, 22, 18));
    setColour(juce::ComboBox::textColourId, text);
    setColour(juce::ComboBox::arrowColourId, accent);
    setColour(juce::PopupMenu::backgroundColourId, lift(juce::Colour::fromRGB(26, 29, 34)));
    setColour(juce::PopupMenu::textColourId, text);
    setColour(juce::PopupMenu::headerTextColourId, accent);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour::fromRGB(25, 22, 18));
    setColour(juce::TooltipWindow::backgroundColourId, section);
    setColour(juce::TooltipWindow::textColourId, text);
}

void NDuckLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                        float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider)
{
    auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height)).reduced(3.0f);
    if (bounds.isEmpty())
        return;

    const float size = juce::jmin(bounds.getWidth(), bounds.getHeight());
    bounds = bounds.withSizeKeepingCentre(size, size);
    const auto centre = bounds.getCentre();
    const float radius = size * 0.5f;
    const float trackRadius = radius - 2.0f;
    const float trackThickness = juce::jmax(2.5f, radius * 0.12f);
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const float alpha = slider.isEnabled() ? 1.0f : 0.35f;

    juce::Path track;
    track.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(juce::Colour::fromRGB(52, 57, 66).withMultipliedAlpha(alpha));
    g.strokePath(track, juce::PathStrokeType(trackThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const bool bipolar = static_cast<bool>(slider.getProperties()["bipolar"]);
    const float arcStart = bipolar ? (rotaryStartAngle + rotaryEndAngle) * 0.5f : rotaryStartAngle;
    juce::Path valueArc;
    valueArc.addCentredArc(centre.x, centre.y, trackRadius, trackRadius, 0.0f, juce::jmin(arcStart, angle), juce::jmax(arcStart, angle), true);
    g.setColour(accent.withMultipliedAlpha(alpha));
    g.strokePath(valueArc, juce::PathStrokeType(trackThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto face = bounds.reduced(trackThickness + 4.0f);
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillEllipse(face.translated(0.0f, 1.5f));
    g.setColour(lift(juce::Colour::fromRGB(26, 29, 34)).withMultipliedAlpha(alpha));
    g.fillEllipse(face);
    g.setColour(juce::Colour::fromRGB(90, 96, 106).withAlpha(0.72f * alpha));
    g.drawEllipse(face, 1.2f);
    g.setColour(outlineDark);
    g.drawEllipse(face.reduced(1.0f), 1.0f);

    const float faceRadius = face.getWidth() * 0.5f;
    g.setColour(juce::Colour::fromRGB(245, 242, 236).withMultipliedAlpha(alpha));
    g.drawLine({ pointOnCircle(centre, angle, faceRadius * 0.3f), pointOnCircle(centre, angle, faceRadius * 0.9f) }, 2.2f);
}

void NDuckLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float, float,
                                        juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height));
    const float alpha = slider.isEnabled() ? 1.0f : 0.35f;
    const auto track = bounds.withSizeKeepingCentre(bounds.getWidth(), 5.0f);

    g.setColour(juce::Colour::fromRGB(52, 57, 66).withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(track, 2.5f);
    g.setColour(accent.withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(track.withRight(sliderPos), 2.5f);

    const auto thumb = juce::Rectangle<float>(14.0f, 14.0f).withCentre({ sliderPos, track.getCentreY() });
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillEllipse(thumb.translated(0.0f, 1.0f));
    g.setColour(text.withMultipliedAlpha(alpha));
    g.fillEllipse(thumb);
}

void NDuckLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                            bool highlighted, bool down)
{
    auto bounds = button.getLocalBounds().toFloat().reduced(0.6f);
    const bool active = button.getToggleState();
    const float interaction = down ? 0.18f : (highlighted ? 0.08f : 0.0f);
    auto fill = active ? accent : lift(backgroundColour);
    fill = fill.interpolatedWith(juce::Colours::white, interaction * 0.12f).withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f);

    g.setColour(juce::Colours::black.withAlpha(0.18f));
    g.drawRoundedRectangle(bounds.expanded(0.7f), 4.7f, 1.0f);
    g.setColour(fill);
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(outlineDark);
    g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
}

void NDuckLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    const auto colour = button.findColour(button.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    g.setFont(getTextButtonFont(button, button.getHeight()));
    g.setColour(colour.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.45f));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(4, 0), juce::Justification::centred, 1);
}

juce::Font NDuckLookAndFeel::getTextButtonFont(juce::TextButton& button, int buttonHeight)
{
    const auto label = button.getButtonText();
    if (label == "<" || label == ">")
        return font(static_cast<float>(buttonHeight) * 0.64f, juce::Font::bold);
    if (label.length() == 1)
        return font(static_cast<float>(buttonHeight) * 0.56f, juce::Font::bold);
    return font(juce::jmin(11.6f, static_cast<float>(buttonHeight) * 0.46f), juce::Font::bold);
}

void NDuckLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool, int buttonX, int buttonY, int buttonW, int buttonH,
                                    juce::ComboBox& box)
{
    auto bounds = juce::Rectangle<float>(static_cast<float>(width), static_cast<float>(height)).reduced(0.6f);
    const bool active = box.isPopupActive();
    g.setColour((active ? lift(juce::Colour::fromRGB(41, 46, 53)) : section).withMultipliedAlpha(box.isEnabled() ? 1.0f : 0.5f));
    g.fillRoundedRectangle(bounds, 4.0f);
    drawOutline(g, bounds, 4.0f);

    auto arrowArea = juce::Rectangle<float>(static_cast<float>(buttonX), static_cast<float>(buttonY), static_cast<float>(buttonW), static_cast<float>(buttonH))
                         .withSizeKeepingCentre(9.0f, 5.0f);
    juce::Path arrow;
    arrow.addTriangle(arrowArea.getX(), arrowArea.getY(), arrowArea.getRight(), arrowArea.getY(), arrowArea.getCentreX(), arrowArea.getBottom());
    g.setColour((active ? accentBright : accent).withMultipliedAlpha(box.isEnabled() ? 1.0f : 0.4f));
    g.fillPath(arrow);
}

juce::Font NDuckLookAndFeel::getComboBoxFont(juce::ComboBox& box)
{
    return font(juce::jmin(13.0f, static_cast<float>(box.getHeight()) * 0.52f), juce::Font::bold);
}

void NDuckLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(6, 1, box.getWidth() - 24, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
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
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setMouseDragSensitivity(220);
    setupDoubleClickReset(slider, *param);
    slider.setTooltip(caption + " - double-click to reset");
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
    g.setFont(font(10.5f, dragging ? juce::Font::bold : juce::Font::plain));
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
    g.setFont(font(11.0f, juce::Font::bold));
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

#pragma once

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

/** nComp-style look: dark panels, amber accent. */
class NDuckLookAndFeel : public juce::LookAndFeel_V4
{
public:
    NDuckLookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                          float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawLinearSlider(juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                          float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    void drawComboBox(juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                      int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override;
};

/** Formats a parameter value with its unit, without "-0.00". */
juce::String formatParameterValue(juce::RangedAudioParameter& param, double value);

/** Rotary knob with caption and live value underneath. */
class Knob : public juce::Component
{
public:
    Knob(juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& caption);

    void paint(juce::Graphics&) override;
    void resized() override;
    juce::Slider& getSlider() noexcept { return slider; }
    void setBipolar(bool bipolar) { slider.getProperties().set("bipolar", bipolar); }

private:
    juce::Slider slider;
    juce::String caption;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
};

/** Horizontal slider with a caption on the left and the value on the right. */
class LabeledSlider : public juce::Component
{
public:
    LabeledSlider(juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& caption,
                  int captionWidth = 70, int valueWidth = 64);

    void paint(juce::Graphics&) override;
    void resized() override;
    juce::Slider& getSlider() noexcept { return slider; }

private:
    juce::Slider slider;
    juce::String caption;
    int captionWidth, valueWidth;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
};

/** Toggle button bound to an Off/On choice parameter. */
class ParamToggle : public juce::TextButton
{
public:
    ParamToggle(juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& text);

private:
    juce::AudioProcessorValueTreeState::ButtonAttachment attachment;
};

/** Row of buttons bound to a choice parameter (segmented control). */
class ChoiceButtons : public juce::Component
{
public:
    ChoiceButtons(juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::StringArray& labels,
                  int gap = 4);

    void resized() override;
    int getSelected() const noexcept { return selected; }
    std::function<void(int)> onChange;
    juce::TextButton& getButton(int index) { return *buttons[static_cast<size_t>(index)]; }

private:
    void update(int index);

    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    int selected { -1 };
    int gap;
};

class PowerButton : public juce::Button
{
public:
    PowerButton() : juce::Button("Power") { setClickingTogglesState(true); }
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
};

/** Vertical gain-reduction bar with peak hold. */
class DuckMeter : public juce::Component
{
public:
    void setGain(float currentGain, float peakGain);
    void paint(juce::Graphics&) override;

private:
    float current { 1.0f };
    float peakHoldDb { 0.0f };
    int holdFrames { 0 };
};

/** Small LED that flashes on each trigger / cycle start. */
class Led : public juce::Component
{
public:
    void trigger() { level = 1.0f; repaint(); }
    void decay();
    void paint(juce::Graphics&) override;

private:
    float level { 0.0f };
};

/** Thumbnail button that draws a curve shape. */
class ShapeButton : public juce::Button
{
public:
    ShapeButton(const juce::String& name, std::function<float(float)> shape);
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;

private:
    std::function<float(float)> shape;
};

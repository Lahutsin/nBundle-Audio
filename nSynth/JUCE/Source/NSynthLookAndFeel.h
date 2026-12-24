#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "UiPalette.h"

class NSynthLookAndFeel : public juce::LookAndFeel_V4
{
public:
    NSynthLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (11.2f)); }
    // Tight custom text bounds (no 30 px default LookAndFeel_V4 arrow gutter) prevents "Sa..." / "Ladde..." clipping.
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (3, 1, juce::jmax (1, box.getWidth() - 16), box.getHeight() - 2);
        label.setBorderSize (juce::BorderSize<int> (0, 2, 0, 1));
        label.setFont (getComboBoxFont (box));
        label.setMinimumHorizontalScale (0.55f);
    }
    juce::Label* createSliderTextBox (juce::Slider& s) override;

    static juce::Colour accentFor (const juce::Component&);
};

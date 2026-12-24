#include "NSynthLookAndFeel.h"

using namespace nSynth::ui;

NSynthLookAndFeel::NSynthLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, kText);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, kText);
    setColour (juce::ComboBox::backgroundColourId, kSurfaceWell);
    setColour (juce::ComboBox::textColourId, kText);
    setColour (juce::ComboBox::outlineColourId, kOutline);
    setColour (juce::ComboBox::arrowColourId, kTextDim);
    setColour (juce::PopupMenu::backgroundColourId, kPanel);
    setColour (juce::PopupMenu::textColourId, kText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kUpperAccent.withAlpha (0.24f));
    setColour (juce::PopupMenu::highlightedTextColourId, kText);
    setColour (juce::ToggleButton::textColourId, kText);
    setColour (juce::ToggleButton::tickColourId, kUpperAccent);
    setColour (juce::TextButton::buttonColourId, kPanelRaised);
    setColour (juce::TextButton::buttonOnColourId, kUpperAccent);
    setColour (juce::TextButton::textColourOffId, kText.withAlpha (0.88f));
    setColour (juce::TextButton::textColourOnId, kText);
    setColour (juce::ResizableWindow::backgroundColourId, kBackground);
}

juce::Colour NSynthLookAndFeel::accentFor (const juce::Component& c)
{
    const auto v = c.getProperties()["accent"];
    return v.isVoid() ? kUpperAccent : juce::Colour ((juce::uint32) (juce::int64) v);
}

juce::Label* NSynthLookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = juce::LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (juce::Font (juce::FontOptions (10.8f)));
    l->setColour (juce::Label::textColourId, kText.withAlpha (0.92f));
    l->setMinimumHorizontalScale (0.65f);
    l->setBorderSize (juce::BorderSize<int> (0, 1, 0, 1));
    return l;
}

void NSynthLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                              bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    const bool isOn = button.getToggleState();
    const bool flatLeft = button.isConnectedOnLeft();
    const bool flatRight = button.isConnectedOnRight();
    const float corner = 4.5f;

    juce::Path shape;
    shape.addRoundedRectangle (bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(),
                               corner, corner, ! flatLeft, ! flatRight, ! flatLeft, ! flatRight);

    const float alpha = button.isEnabled() ? 1.0f : 0.42f;
    if (isOn)
    {
        const auto accent = backgroundColour;
        // Luminous tinted glass fill with a crisp accent border rather than a heavy flat block.
        const auto top = accent.interpolatedWith (kPanelTop, 0.58f).brighter (shouldDrawButtonAsHighlighted ? 0.14f : 0.04f);
        const auto bottom = accent.interpolatedWith (kPanel, 0.72f);
        g.setGradientFill (juce::ColourGradient (top.withMultipliedAlpha (alpha), bounds.getX(), bounds.getY(),
                                                 bottom.withMultipliedAlpha (alpha), bounds.getX(), bounds.getBottom(), false));
        g.fillPath (shape);

        // Subtle inner top highlight for tactile hardware feel.
        g.setColour (accent.brighter (0.45f).withAlpha (0.28f * alpha));
        g.drawHorizontalLine (juce::roundToInt (bounds.getY() + 1.0f),
                              bounds.getX() + (flatLeft ? 0.5f : corner),
                              bounds.getRight() - (flatRight ? 0.5f : corner));

        g.setColour (accent.withAlpha ((shouldDrawButtonAsHighlighted ? 0.95f : 0.78f) * alpha));
        g.strokePath (shape, juce::PathStrokeType (1.1f));
    }
    else
    {
        auto top = kPanelRaised.brighter (shouldDrawButtonAsDown ? -0.08f : shouldDrawButtonAsHighlighted ? 0.12f : 0.02f);
        auto bottom = kPanel.darker (shouldDrawButtonAsDown ? 0.15f : 0.08f);
        g.setGradientFill (juce::ColourGradient (top.withMultipliedAlpha (alpha), bounds.getX(), bounds.getY(),
                                                 bottom.withMultipliedAlpha (alpha), bounds.getX(), bounds.getBottom(), false));
        g.fillPath (shape);

        if (! shouldDrawButtonAsDown)
        {
            g.setColour (juce::Colours::white.withAlpha (0.06f * alpha));
            g.drawHorizontalLine (juce::roundToInt (bounds.getY() + 1.0f),
                                  bounds.getX() + (flatLeft ? 0.5f : corner),
                                  bounds.getRight() - (flatRight ? 0.5f : corner));
        }

        g.setColour ((shouldDrawButtonAsHighlighted ? kOutlineLight : kOutline).withMultipliedAlpha (alpha));
        g.strokePath (shape, juce::PathStrokeType (1.0f));
    }
}

void NSynthLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool shouldDrawButtonAsHighlighted, bool)
{
    const float fontSize = juce::jlimit (8.5f, 11.0f, (float) button.getHeight() * 0.46f);
    g.setFont (juce::Font (juce::FontOptions (fontSize)).boldened());
    const bool isOn = button.getToggleState();
    auto colour = button.findColour (isOn ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    if (! isOn && shouldDrawButtonAsHighlighted)
        colour = kText;
    g.setColour (colour.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.42f));
    const auto textBounds = button.getLocalBounds().reduced (3, 1);
    g.drawFittedText (button.getButtonText(), textBounds, juce::Justification::centred, 1, 0.58f);
}

void NSynthLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                          bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    // Illuminated studio hardware LED switch instead of a stark wireframe checkbox.
    const auto bounds = button.getLocalBounds().toFloat();
    const float side = juce::jlimit (14.0f, 20.0f, juce::jmin (bounds.getWidth(), bounds.getHeight()) - 2.0f);
    const auto box = juce::Rectangle<float> (side, side).withCentre (bounds.getCentre());
    const bool on = button.getToggleState();
    const auto accent = button.findColour (juce::ToggleButton::tickColourId);
    const float alpha = button.isEnabled() ? 1.0f : 0.42f;

    // Recessed dark bezel
    g.setColour (kSurfaceWell.withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (box, 4.5f);
    g.setColour ((on ? accent.withAlpha (0.85f) : shouldDrawButtonAsHighlighted ? kOutlineLight : kOutline).withMultipliedAlpha (alpha));
    g.drawRoundedRectangle (box.reduced (0.5f), 4.5f, on ? 1.2f : 1.0f);

    if (on)
    {
        // Soft LED bloom inside the switch housing
        const auto led = box.reduced (3.8f);
        g.setColour (accent.withAlpha (0.28f * alpha));
        g.fillRoundedRectangle (box.reduced (1.8f), 3.2f);
        g.setGradientFill (juce::ColourGradient (accent.brighter (0.45f).withMultipliedAlpha (alpha), led.getX(), led.getY(),
                                                 accent.darker (0.12f).withMultipliedAlpha (alpha), led.getX(), led.getBottom(), false));
        g.fillRoundedRectangle (led, 2.5f);
        // Tiny specular glint at top of the illuminated lens
        g.setColour (juce::Colours::white.withAlpha (0.38f * alpha));
        g.fillRoundedRectangle (led.withHeight (juce::jmax (1.5f, led.getHeight() * 0.28f)).reduced (1.2f, 0.5f), 1.0f);
    }
    else
    {
        // Unlit matte cap inside the bezel
        const auto cap = box.reduced (4.0f);
        g.setColour ((shouldDrawButtonAsDown ? kPanel : shouldDrawButtonAsHighlighted ? kPanelRaised : kPanel.brighter (0.04f))
                         .withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (cap, 2.2f);
    }
}

void NSynthLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                                      int, int, int, int, juce::ComboBox& box)
{
    const auto bounds = juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);
    const bool hot = box.isMouseOver() || isButtonDown || box.isPopupActive();
    const auto accent = accentFor (box);

    g.setGradientFill (juce::ColourGradient (kSurfaceWell.brighter (0.04f), bounds.getX(), bounds.getY(),
                                             kSurfaceWell, bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle (bounds, 4.0f);

    g.setColour (hot ? accent.withAlpha (0.75f) : kOutline);
    g.drawRoundedRectangle (bounds, 4.0f, 1.0f);

    // Clean minimal chevron tucked to right edge so narrow ComboBoxes never clip text
    const auto arrowZone = bounds.withTrimmedLeft (bounds.getWidth() - 14.0f).withSizeKeepingCentre (6.5f, 3.8f);
    juce::Path chevron;
    chevron.startNewSubPath (arrowZone.getTopLeft());
    chevron.lineTo (arrowZone.getCentreX(), arrowZone.getBottom());
    chevron.lineTo (arrowZone.getTopRight());
    g.setColour (hot ? kText : kTextDim);
    g.strokePath (chevron, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void NSynthLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    const auto r = juce::Rectangle<int> (0, 0, width, height).toFloat();
    g.setColour (kPanel.darker (0.12f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (kOutlineLight);
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
}

void NSynthLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (1.5f);
    const float outer = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    if (outer < 4.0f)
        return;

    // Room for the modulation ring outside the value arc.
    const float ringW = juce::jmax (1.5f, outer * 0.068f);
    const float radius = outer - ringW - 1.6f;
    const auto centre = bounds.getCentre();
    const float lineW = juce::jmax (1.8f, radius * 0.165f);
    const float arcR = radius - lineW * 0.5f;
    const float angle = start + pos * (end - start);
    const auto accent = accentFor (s);
    const bool hot = s.isMouseOverOrDragging();
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;

    const auto& props = s.getProperties();
    if ((bool) props.getWithDefault ("modOn", false))
    {
        // Modulation ring: soft outer bloom + crisp range arc + glowing live dot.
        const float ringR = outer - ringW * 0.5f;
        auto angleAt = [&] (float p) { return start + juce::jlimit (0.0f, 1.0f, p) * (end - start); };
        const float low = pos + (float) props.getWithDefault ("modLow", 0.0f);
        const float high = pos + (float) props.getWithDefault ("modHigh", 0.0f);
        juce::Path ring;
        ring.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, angleAt (low), angleAt (high), true);
        g.setColour (kModAccent.withAlpha (0.24f));
        g.strokePath (ring, juce::PathStrokeType (ringW * 2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (kModAccent.withAlpha (0.92f));
        g.strokePath (ring, juce::PathStrokeType (ringW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float liveAngle = angleAt (pos + (float) props.getWithDefault ("modLive", 0.0f));
        const juce::Point<float> dot (centre.x + ringR * std::sin (liveAngle), centre.y - ringR * std::cos (liveAngle));
        g.setColour (kModAccent.withAlpha (0.45f));
        g.fillEllipse (juce::Rectangle<float> (ringW * 3.4f, ringW * 3.4f).withCentre (dot));
        g.setColour (kText);
        g.fillEllipse (juce::Rectangle<float> (ringW * 2.1f, ringW * 2.1f).withCentre (dot));
    }

    // Recessed arc track groove
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, start, end, true);
    g.setColour (kSurfaceWell);
    g.strokePath (track, juce::PathStrokeType (lineW + 1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (kOutline.withAlpha (0.85f));
    g.strokePath (track, juce::PathStrokeType (lineW * 0.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Bipolar centre reference tick at 12 o'clock
    if (bipolar && radius > 10.0f)
    {
        const float midAngle = (start + end) * 0.5f;
        const float innerTick = arcR - lineW * 0.55f;
        const float outerTick = arcR + lineW * 0.65f;
        g.setColour (kTextDim.withAlpha (0.6f));
        g.drawLine (centre.x + innerTick * std::sin (midAngle), centre.y - innerTick * std::cos (midAngle),
                    centre.x + outerTick * std::sin (midAngle), centre.y - outerTick * std::cos (midAngle), 1.1f);
    }

    // Active value arc with subtle luminous bloom
    const float from = bipolar ? (start + end) * 0.5f : start;
    if (std::abs (angle - from) > 1.0e-3f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (accent.withAlpha (hot ? 0.30f : 0.18f));
        g.strokePath (value, juce::PathStrokeType (lineW * 2.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (hot ? accent.brighter (0.15f) : accent);
        g.strokePath (value, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Machined metallic knob cap: drop shadow, outer bezel, brushed vertical gradient, specular rim
    const float capR = radius * 0.68f;
    const auto capBounds = juce::Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (centre);
    g.setColour (juce::Colours::black.withAlpha (0.48f));
    g.fillEllipse (capBounds.translated (0.0f, juce::jmax (1.0f, capR * 0.12f)));

    g.setGradientFill (juce::ColourGradient (kPanelRaised.brighter (hot ? 0.22f : 0.12f), capBounds.getX(), capBounds.getY(),
                                             kSurfaceWell.brighter (0.06f), capBounds.getX(), capBounds.getBottom(), false));
    g.fillEllipse (capBounds);

    // Subtle specular rim around the cap edge
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (hot ? 0.24f : 0.14f), capBounds.getX(), capBounds.getY(),
                                             juce::Colours::black.withAlpha (0.35f), capBounds.getX(), capBounds.getBottom(), false));
    g.drawEllipse (capBounds.reduced (0.5f), 1.0f);

    // Inner recessed dish on larger knobs for tactile hardware depth
    if (capR >= 10.0f)
    {
        const auto dish = capBounds.reduced (capR * 0.22f);
        g.setGradientFill (juce::ColourGradient (kPanel.darker (0.12f), dish.getX(), dish.getY(),
                                                 kPanelRaised.brighter (0.04f), dish.getX(), dish.getBottom(), false));
        g.fillEllipse (dish);
    }

    // Crisp pointer indicator
    const float ptrW = juce::jmax (1.5f, lineW * 0.68f);
    const float ptrH = capR * 0.62f;
    juce::Path pointer;
    pointer.addRoundedRectangle (-ptrW * 0.5f, -capR * 0.86f, ptrW, ptrH, ptrW * 0.5f);
    g.setColour (hot ? accent.brighter (0.4f) : kText);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
}

void NSynthLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                          juce::Slider::SliderStyle style, juce::Slider& s)
{
    const auto r = juce::Rectangle<int> (x, y, w, h).toFloat();
    const bool horizontal = style == juce::Slider::LinearHorizontal;
    const auto track = horizontal ? r.withSizeKeepingCentre (r.getWidth(), 6.0f) : r.withSizeKeepingCentre (6.0f, r.getHeight());
    const auto accent = accentFor (s);
    const bool hot = s.isMouseOverOrDragging();

    // Recessed groove
    g.setColour (kSurfaceWell);
    g.fillRoundedRectangle (track, 3.0f);
    g.setColour (kOutline);
    g.drawRoundedRectangle (track, 3.0f, 0.8f);

    const float centrePos = horizontal ? r.getCentreX() : r.getCentreY();
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;

    if (horizontal)
    {
        if (bipolar)
        {
            g.setColour (kTextDim.withAlpha (0.5f));
            g.drawVerticalLine (juce::roundToInt (centrePos), track.getY() - 2.0f, track.getBottom() + 2.0f);
        }
        const float from = bipolar ? centrePos : r.getX();
        const auto fill = juce::Rectangle<float>::leftTopRightBottom (juce::jmin (from, pos), track.getY(), juce::jmax (from, pos), track.getBottom());
        if (fill.getWidth() > 0.5f)
        {
            g.setColour (accent.withAlpha (0.28f));
            g.fillRoundedRectangle (fill.expanded (0.0f, 1.5f), 3.5f);
            g.setColour (hot ? accent.brighter (0.15f) : accent);
            g.fillRoundedRectangle (fill, 3.0f);
        }

        // Machined fader cap
        const auto thumb = juce::Rectangle<float> (8.0f, juce::jmin (18.0f, r.getHeight() * 0.85f)).withCentre ({ pos, r.getCentreY() });
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (thumb.translated (0.0f, 1.0f), 2.5f);
        g.setGradientFill (juce::ColourGradient (kText, thumb.getX(), thumb.getY(),
                                                 kText.darker (0.25f), thumb.getX(), thumb.getBottom(), false));
        g.fillRoundedRectangle (thumb, 2.5f);
        g.setColour (kBackground.withAlpha (0.5f));
        g.drawVerticalLine (juce::roundToInt (thumb.getCentreX()), thumb.getY() + 3.0f, thumb.getBottom() - 3.0f);
    }
    else
    {
        const float from = bipolar ? centrePos : r.getBottom();
        const auto fill = juce::Rectangle<float>::leftTopRightBottom (track.getX(), juce::jmin (from, pos), track.getRight(), juce::jmax (from, pos));
        if (fill.getHeight() > 0.5f)
        {
            g.setColour (accent.withAlpha (0.28f));
            g.fillRoundedRectangle (fill.expanded (1.5f, 0.0f), 3.5f);
            g.setColour (hot ? accent.brighter (0.15f) : accent);
            g.fillRoundedRectangle (fill, 3.0f);
        }

        const auto thumb = juce::Rectangle<float> (juce::jmin (18.0f, r.getWidth() * 0.85f), 8.0f).withCentre ({ r.getCentreX(), pos });
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (thumb.translated (0.0f, 1.0f), 2.5f);
        g.setGradientFill (juce::ColourGradient (kText, thumb.getX(), thumb.getY(),
                                                 kText.darker (0.25f), thumb.getX(), thumb.getBottom(), false));
        g.fillRoundedRectangle (thumb, 2.5f);
    }
}

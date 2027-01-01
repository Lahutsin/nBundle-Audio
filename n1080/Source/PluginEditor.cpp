#include "PluginEditor.h"
#include "FactoryPresets.h"
#include "WaveRom.h"

namespace n1080
{

// ============================================================================
// Unified N1080LookAndFeel — Single clean studio typeface + machined hardware
// ============================================================================
juce::Font N1080LookAndFeel::uiFont(float size, bool bold)
{
    auto opts = juce::FontOptions("Helvetica Neue", size, bold ? juce::Font::bold : juce::Font::plain);
    return juce::Font(opts);
}

juce::Font N1080LookAndFeel::lcdFont(float size)
{
    auto opts = juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), size, juce::Font::bold);
    return juce::Font(opts);
}

N1080LookAndFeel::N1080LookAndFeel()
{
    setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff101217));
    setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff303642));
    setColour(juce::ComboBox::textColourId, juce::Colour(0xffe4e8f0));
    setColour(juce::ComboBox::arrowColourId, juce::Colour(0xff9aa3b2));
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff14171e));
    setColour(juce::PopupMenu::textColourId, juce::Colour(0xffe4e8f0));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xff3a2f1a));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour(0xfff5c970));
    setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffcfd5df));
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
}

void N1080LookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h,
                                        float sliderPos, float rotaryStartAngle,
                                        float rotaryEndAngle, juce::Slider& slider)
{
    const float sz = std::min(static_cast<float>(w), static_cast<float>(h)) - 2.0f;
    const float cx = static_cast<float>(x) + static_cast<float>(w) * 0.5f;
    const float cy = static_cast<float>(y) + static_cast<float>(h) * 0.5f;
    const float rOuter = sz * 0.48f;
    const float rCap   = rOuter * 0.74f;
    const float angle  = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);

    // Subtle track arc
    juce::Path track;
    track.addCentredArc(cx, cy, rOuter - 1.5f, rOuter - 1.5f, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(juce::Colour(0xff262b35));
    g.strokePath(track, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Active value arc (bipolar aware if min < 0 < max)
    const bool bipolar = (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0);
    const float zeroPos = bipolar
        ? static_cast<float>((0.0 - slider.getMinimum()) / (slider.getMaximum() - slider.getMinimum()))
        : 0.0f;
    const float startArc = rotaryStartAngle + zeroPos * (rotaryEndAngle - rotaryStartAngle);
    if (std::abs(angle - startArc) > 0.01f)
    {
        juce::Path valArc;
        valArc.addCentredArc(cx, cy, rOuter - 1.5f, rOuter - 1.5f, 0.0f,
                             std::min(startArc, angle), std::max(startArc, angle), true);
        g.setColour(accent.withAlpha(0.24f));
        g.strokePath(valArc, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(accent);
        g.strokePath(valArc, juce::PathStrokeType(2.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Recessed knob well shadow
    g.setColour(juce::Colour(0xff07080a));
    g.fillEllipse(cx - rCap - 1.5f, cy - rCap - 1.5f, (rCap + 1.5f) * 2.0f, (rCap + 1.5f) * 2.0f);

    // Machined brushed-gunmetal cylindrical hardware cap
    juce::Rectangle<float> cap(cx - rCap, cy - rCap, rCap * 2.0f, rCap * 2.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3c414d), cap.getX(), cap.getY(),
                                           juce::Colour(0xff181b21), cap.getRight(), cap.getBottom(), false));
    g.fillEllipse(cap);
    g.setColour(juce::Colour(0xff5a6272).withAlpha(0.65f));
    g.drawEllipse(cap.reduced(0.4f), 0.9f);

    // Inner recessed bevel
    g.setColour(juce::Colour(0xff1d2027));
    g.fillEllipse(cap.reduced(2.6f));

    // Crisp tapered pointer needle (rotated from 12 o'clock)
    const float rad = angle - juce::MathConstants<float>::halfPi;
    const float x1 = cx + std::cos(rad) * (rCap * 0.22f);
    const float y1 = cy + std::sin(rad) * (rCap * 0.22f);
    const float x2 = cx + std::cos(rad) * (rCap * 0.86f);
    const float y2 = cy + std::sin(rad) * (rCap * 0.86f);
    g.setColour(juce::Colour(0xfff2f5fa));
    g.drawLine(x1, y1, x2, y2, 1.8f);
}

void N1080LookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                                    int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(isButtonDown ? 0xff1a1d24 : 0xff12151b), r.getX(), r.getY(),
                                           juce::Colour(0xff0b0d11), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, 3.0f);

    g.setColour(box.isMouseOver() ? juce::Colour(0xff525a6a) : juce::Colour(0xff2e3440));
    g.drawRoundedRectangle(r, 3.0f, 0.9f);

    // Subtle crisp chevron
    const float ax = r.getRight() - 12.0f;
    const float ay = r.getCentreY() - 1.5f;
    juce::Path p;
    p.startNewSubPath(ax - 3.5f, ay);
    p.lineTo(ax, ay + 3.5f);
    p.lineTo(ax + 3.5f, ay);
    g.setColour(juce::Colour(0xff9aa3b2));
    g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
}

void N1080LookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                            const juce::Colour&,
                                            bool isHighlighted, bool isDown)
{
    auto r = button.getLocalBounds().toFloat().reduced(0.5f);
    const bool toggled = button.getToggleState();

    const juce::Colour topCol = toggled
        ? juce::Colour(isHighlighted ? 0xff5a4623 : 0xff49381c)
        : juce::Colour(isDown ? 0xff181b21 : (isHighlighted ? 0xff2b303a : 0xff20242c));
    const juce::Colour botCol = toggled
        ? juce::Colour(0xff2a200f)
        : juce::Colour(0xff13161b);

    g.setGradientFill(juce::ColourGradient(topCol, r.getX(), r.getY(), botCol, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, 3.0f);

    g.setColour(toggled ? juce::Colour(0xffeab354).withAlpha(0.75f)
                        : (isHighlighted ? juce::Colour(0xff525a6a) : juce::Colour(0xff303642)));
    g.drawRoundedRectangle(r, 3.0f, 0.9f);
}

void N1080LookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                      bool isHighlighted, bool)
{
    const bool toggled = button.getToggleState();
    g.setFont(uiFont(button.getHeight() <= 21 ? 10.0f : 10.5f, true));
    g.setColour(toggled ? juce::Colour(0xfff6cf7a)
                        : (isHighlighted ? juce::Colour(0xfff0f4fa) : juce::Colour(0xffc3cbd8)));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(4, 1),
                     juce::Justification::centred, 1);
}

void N1080LookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    g.fillAll(juce::Colour(0xff13161c));
    g.setColour(juce::Colour(0xff353c4a));
    g.drawRect(0, 0, width, height, 1);
}

void N1080LookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                                         bool isSeparator, bool isActive, bool isHighlighted,
                                         bool isTicked, bool, const juce::String& text,
                                         const juce::String&, const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator)
    {
        g.setColour(juce::Colour(0xff282e3a));
        g.drawHorizontalLine(area.getCentreY(), static_cast<float>(area.getX() + 6), static_cast<float>(area.getRight() - 6));
        return;
    }
    auto r = area.reduced(3, 1);
    if (isHighlighted && isActive)
    {
        g.setColour(juce::Colour(0xff3d3018));
        g.fillRoundedRectangle(r.toFloat(), 3.0f);
    }
    g.setFont(uiFont(11.5f, !isActive));
    g.setColour(!isActive ? juce::Colour(0xffeab354)
                          : (isHighlighted ? juce::Colour(0xfff6cf7a) : juce::Colour(0xffdde2ec)));
    g.drawText((isTicked ? "* " : "  ") + text, r.reduced(6, 0), juce::Justification::centredLeft, true);
}

// ============================================================================
// Shared 2U Rack Ear Strip (compact 28px width)
// ============================================================================
void drawRackEarStrip(juce::Graphics& g, juce::Rectangle<float> ear, bool isLeft)
{
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff23262d), ear.getX(), ear.getY(),
                                           juce::Colour(0xff13151a), ear.getRight(), ear.getY(), false));
    g.fillRect(ear);

    const float seamX = isLeft ? ear.getRight() - 1.0f : ear.getX();
    g.setColour(juce::Colours::black.withAlpha(0.85f));
    g.drawVerticalLine(static_cast<int>(seamX), ear.getY(), ear.getBottom());
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.drawVerticalLine(static_cast<int>(seamX + (isLeft ? 1.0f : -1.0f)), ear.getY(), ear.getBottom());

    for (float frac : { 0.17f, 0.83f })
    {
        const float cy = ear.getY() + ear.getHeight() * frac;
        const float cx = ear.getCentreX();
        auto slot = juce::Rectangle<float>(cx - 8.5f, cy - 5.0f, 17.0f, 10.0f);
        g.setColour(juce::Colour(0xff07080a));
        g.fillRoundedRectangle(slot, 5.0f);
        g.setColour(juce::Colour(0xff3c424d));
        g.drawRoundedRectangle(slot, 5.0f, 1.0f);

        auto screw = juce::Rectangle<float>(cx - 4.5f, cy - 4.5f, 9.0f, 9.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff9aa3b2), screw.getX(), screw.getY(),
                                               juce::Colour(0xff3d434f), screw.getRight(), screw.getBottom(), false));
        g.fillEllipse(screw);
        g.setColour(juce::Colour(0xff191c22));
        g.drawLine(cx - 2.6f, cy, cx + 2.6f, cy, 1.2f);
        g.drawLine(cx, cy - 2.6f, cx, cy + 2.6f, 1.2f);
    }
}

// ============================================================================
// HardwareButton — Authentic tactile JV-1080 push-button with top-slit LED
// ============================================================================
HardwareButton::HardwareButton(const juce::String& labelText, bool hasLed,
                               juce::Colour ledColour, bool isAccent)
    : label_(labelText), hasLed_(hasLed), isAccent_(isAccent), ledColour_(ledColour)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void HardwareButton::setLedState(bool on) noexcept
{
    if (ledOn_ != on) { ledOn_ = on; repaint(); }
}

void HardwareButton::setPrimaryText(const juce::String& t)
{
    if (label_ != t) { label_ = t; repaint(); }
}

void HardwareButton::setTopLegend(const juce::String& t)
{
    if (topLegend_ != t) { topLegend_ = t; repaint(); }
}

void HardwareButton::setBottomLegend(const juce::String& t)
{
    if (bottomLegend_ != t) { bottomLegend_ = t; repaint(); }
}

void HardwareButton::setLegendHighlight(bool topBright, bool bottomBright) noexcept
{
    if (topBright_ != topBright || bottomBright_ != bottomBright)
    {
        topBright_ = topBright;
        bottomBright_ = bottomBright;
        repaint();
    }
}

void HardwareButton::paint(juce::Graphics& g)
{
    auto full = getLocalBounds().toFloat();
    const bool hasTop = topLegend_.isNotEmpty();
    const bool hasBot = bottomLegend_.isNotEmpty();

    if (hasTop)
    {
        auto topArea = full.removeFromTop(11.0f).reduced(1.0f, 0.0f);
        g.setFont(N1080LookAndFeel::uiFont(full.getWidth() < 32.0f ? 6.8f : 7.8f, topBright_));
        g.setColour(topBright_ ? juce::Colour(0xfff2b24c) : juce::Colour(0xff8e8470));
        g.drawFittedText(topLegend_, topArea.toNearestInt(), juce::Justification::centred, 1, 0.65f);
    }

    juce::Rectangle<float> botArea;
    if (hasBot)
        botArea = full.removeFromBottom(11.0f);

    auto cap = full.reduced(1.5f, 1.5f);
    if (pressed_) cap.translate(0.0f, 1.0f);

    g.setColour(juce::Colour(0xff08090b));
    g.fillRoundedRectangle(cap.expanded(1.0f), 3.0f);

    const juce::Colour topCol = isAccent_
        ? (hovered_ ? juce::Colour(0xff4a3d2b) : juce::Colour(0xff3b3022))
        : (hovered_ ? juce::Colour(0xff3b4049) : juce::Colour(0xff2e3239));
    const juce::Colour botCol = isAccent_ ? juce::Colour(0xff241d14) : juce::Colour(0xff1e2126);

    g.setGradientFill(juce::ColourGradient(topCol, cap.getX(), cap.getY(),
                                           botCol, cap.getX(), cap.getBottom(), false));
    g.fillRoundedRectangle(cap, 2.5f);

    g.setColour(juce::Colours::white.withAlpha(pressed_ ? 0.04f : 0.13f));
    g.drawHorizontalLine(static_cast<int>(cap.getY() + 1.0f), cap.getX() + 2.0f, cap.getRight() - 2.0f);
    g.setColour(juce::Colour(0xff4a505c).withAlpha(hovered_ ? 0.85f : 0.45f));
    g.drawRoundedRectangle(cap, 2.5f, 0.9f);

    if (hasLed_)
    {
        const float ledW = std::min(12.0f, cap.getWidth() * 0.44f);
        auto ledRect = juce::Rectangle<float>(cap.getCentreX() - ledW * 0.5f, cap.getY() + 3.0f, ledW, 3.0f);
        if (ledOn_)
        {
            g.setColour(ledColour_.withAlpha(0.32f));
            g.fillRoundedRectangle(ledRect.expanded(3.0f, 2.0f), 2.5f);
            g.setColour(ledColour_);
            g.fillRoundedRectangle(ledRect, 1.2f);
            g.setColour(juce::Colours::white.withAlpha(0.65f));
            g.fillRoundedRectangle(ledRect.reduced(2.5f, 0.8f), 0.6f);
        }
        else
        {
            g.setColour(juce::Colour(0xff281313));
            g.fillRoundedRectangle(ledRect, 1.0f);
        }
    }

    auto textRect = cap.withTrimmedTop(hasLed_ ? 6.0f : 1.0f);
    g.setColour(ledOn_ ? juce::Colour(0xfff5f7fa) : juce::Colour(0xffcfd5df));
    g.setFont(N1080LookAndFeel::uiFont(cap.getWidth() < 34.0f ? 8.2f : (cap.getWidth() < 44.0f ? 8.5f : 9.2f), true));
    g.drawFittedText(label_, textRect.toNearestInt(), juce::Justification::centred, 1, 0.72f);

    if (hasBot)
    {
        g.setFont(N1080LookAndFeel::uiFont(full.getWidth() < 32.0f ? 7.0f : 7.8f, bottomBright_));
        g.setColour(bottomBright_ ? juce::Colour(0xffc9d2e0) : juce::Colour(0xff6b7280));
        g.drawFittedText(bottomLegend_, botArea.toNearestInt(), juce::Justification::centred, 1, 0.68f);
    }
}

void HardwareButton::mouseDown(const juce::MouseEvent&) { pressed_ = true; repaint(); }

void HardwareButton::mouseUp(const juce::MouseEvent& e)
{
    const bool wasPressed = pressed_;
    pressed_ = false;
    repaint();
    if (wasPressed && getLocalBounds().contains(e.getPosition()) && onClick)
        onClick();
}

void HardwareButton::mouseEnter(const juce::MouseEvent&) { hovered_ = true; repaint(); }
void HardwareButton::mouseExit(const juce::MouseEvent&)  { hovered_ = false; pressed_ = false; repaint(); }

// ============================================================================
// ValueJogDial — Large iconic recessed JV-1080 VALUE encoder dial
// ============================================================================
void ValueJogDial::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced(2.0f);
    const float sz = std::min(b.getWidth(), b.getHeight());
    auto dial = juce::Rectangle<float>(b.getCentreX() - sz * 0.5f, b.getCentreY() - sz * 0.5f, sz, sz);

    g.setColour(juce::Colour(0xff090a0d));
    g.fillEllipse(dial);

    const float rOuter = sz * 0.5f;
    g.setColour(juce::Colour(0xff3a404c));
    for (int i = 0; i < 24; ++i)
    {
        const float a = static_cast<float>(i) * (6.2831853f / 24.0f);
        g.drawLine(dial.getCentreX() + std::cos(a) * (rOuter - 3.5f),
                   dial.getCentreY() + std::sin(a) * (rOuter - 3.5f),
                   dial.getCentreX() + std::cos(a) * (rOuter - 1.0f),
                   dial.getCentreY() + std::sin(a) * (rOuter - 1.0f), 1.0f);
    }

    auto wheel = dial.reduced(4.5f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff343840), wheel.getX(), wheel.getY(),
                                           juce::Colour(0xff14161a), wheel.getRight(), wheel.getBottom(), false));
    g.fillEllipse(wheel);
    g.setColour(juce::Colour(0xff525866));
    g.drawEllipse(wheel, 1.2f);

    auto dish = wheel.reduced(6.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff181a1f), dish.getX(), dish.getY(),
                                           juce::Colour(0xff292d35), dish.getRight(), dish.getBottom(), false));
    g.fillEllipse(dish);

    const float dimpleOrbit = dish.getWidth() * 0.28f;
    const float dx = dish.getCentreX() + std::cos(angleRad_) * dimpleOrbit;
    const float dy = dish.getCentreY() + std::sin(angleRad_) * dimpleOrbit;
    auto dimple = juce::Rectangle<float>(dx - 7.5f, dy - 7.5f, 15.0f, 15.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0b0c0f), dimple.getX(), dimple.getY(),
                                           juce::Colour(0xff353a44), dimple.getRight(), dimple.getBottom(), false));
    g.fillEllipse(dimple);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawEllipse(dimple, 1.0f);
}

void ValueJogDial::mouseDown(const juce::MouseEvent& e) { lastDragY_ = e.y; lastDragX_ = e.x; dragAccum_ = 0.0f; }

void ValueJogDial::mouseDrag(const juce::MouseEvent& e)
{
    const float dy = static_cast<float>(lastDragY_ - e.y);
    const float dx = static_cast<float>(e.x - lastDragX_);
    lastDragY_ = e.y; lastDragX_ = e.x;
    dragAccum_ += dy + dx * 0.5f;
    while (dragAccum_ >= 7.0f)  { dragAccum_ -= 7.0f; angleRad_ += 0.26f; if (onStep) onStep(+1); }
    while (dragAccum_ <= -7.0f) { dragAccum_ += 7.0f; angleRad_ -= 0.26f; if (onStep) onStep(-1); }
    repaint();
}

void ValueJogDial::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const int step = wheel.deltaY > 0.0f ? +1 : (wheel.deltaY < 0.0f ? -1 : 0);
    if (step != 0) { angleRad_ += step * 0.26f; if (onStep) onStep(step); repaint(); }
}

// ============================================================================
// VolumePreviewKnob — Authentic VOLUME (PUSH: PREVIEW) rotary knob
// ============================================================================
VolumePreviewKnob::VolumePreviewKnob(juce::AudioProcessorValueTreeState& apvts) : apvts_(apvts)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void VolumePreviewKnob::paint(juce::Graphics& g)
{
    const float val = nbundle::dsp::loadFloat(apvts_, "volume", 0.85f);
    auto b = getLocalBounds().toFloat().reduced(2.0f);
    const float sz = std::min(b.getWidth(), b.getHeight());
    auto area = juce::Rectangle<float>(b.getCentreX() - sz * 0.5f, b.getCentreY() - sz * 0.5f, sz, sz);

    const float startA = 2.356f, endA = 7.068f, rTick = sz * 0.48f;
    g.setColour(juce::Colour(0xff848c9a));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startA + (endA - startA) * (static_cast<float>(i) / 10.0f);
        g.drawLine(area.getCentreX() + std::cos(a) * (rTick - 4.0f),
                   area.getCentreY() + std::sin(a) * (rTick - 4.0f),
                   area.getCentreX() + std::cos(a) * rTick,
                   area.getCentreY() + std::sin(a) * rTick, (i == 0 || i == 10) ? 1.5f : 1.0f);
    }

    auto cap = area.reduced(6.5f);
    if (pushing_) cap = cap.reduced(1.0f);
    g.setColour(juce::Colour(0xff08090c));
    g.fillEllipse(cap.expanded(1.5f));
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a3e47), cap.getX(), cap.getY(),
                                           juce::Colour(0xff14161b), cap.getRight(), cap.getBottom(), false));
    g.fillEllipse(cap);
    g.setColour(juce::Colour(0xff5a6070));
    g.drawEllipse(cap, 1.0f);

    const float a = startA + (endA - startA) * std::clamp(val, 0.0f, 1.0f);
    const float r = cap.getWidth() * 0.45f;
    g.setColour(juce::Colour(0xfff0f4fa));
    g.drawLine(cap.getCentreX() + std::cos(a) * (r * 0.25f),
               cap.getCentreY() + std::sin(a) * (r * 0.25f),
               cap.getCentreX() + std::cos(a) * (r * 0.92f),
               cap.getCentreY() + std::sin(a) * (r * 0.92f), 2.2f);
}

void VolumePreviewKnob::mouseDown(const juce::MouseEvent& e)
{
    dragStartVal_ = nbundle::dsp::loadFloat(apvts_, "volume", 0.85f);
    dragStartY_ = e.y; dragged_ = false; pushing_ = true; repaint();
}

void VolumePreviewKnob::mouseDrag(const juce::MouseEvent& e)
{
    if (std::abs(e.y - dragStartY_) > 3) dragged_ = true;
    if (dragged_)
    {
        nbundle::dsp::setParamPlain(apvts_, "volume",
            std::clamp(dragStartVal_ + static_cast<float>(dragStartY_ - e.y) / 140.0f, 0.0f, 1.0f));
        repaint();
    }
}

void VolumePreviewKnob::mouseUp(const juce::MouseEvent&)
{
    pushing_ = false; repaint();
    if (!dragged_ && onPreviewClick) onPreviewClick();
}

void VolumePreviewKnob::mouseDoubleClick(const juce::MouseEvent&) { nbundle::dsp::setParamPlain(apvts_, "volume", 0.85f); repaint(); }

void VolumePreviewKnob::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const float cur = nbundle::dsp::loadFloat(apvts_, "volume", 0.85f);
    nbundle::dsp::setParamPlain(apvts_, "volume", std::clamp(cur + wheel.deltaY * 0.08f, 0.0f, 1.0f));
    repaint();
}

// ============================================================================
// BacklitLcd40x2 — Authentic Yellow-Green Backlit 40x2 Dot-Matrix LCD
// ============================================================================
void BacklitLcd40x2::setSnapshot(const PanelSnapshot& s)
{
    if (snap_.lcdLine1 != s.lcdLine1 || snap_.lcdLine2 != s.lcdLine2
        || snap_.powered != s.powered || snap_.lcdContrast != s.lcdContrast)
    {
        snap_ = s;
        repaint();
    }
}

void BacklitLcd40x2::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff090b0e));
    g.fillRoundedRectangle(b, 5.0f);
    g.setColour(juce::Colour(0xff2c313b));
    g.drawRoundedRectangle(b.reduced(0.5f), 5.0f, 1.0f);

    auto glass = b.reduced(6.0f);
    if (!snap_.powered)
    {
        g.setColour(juce::Colour(0xff272e21));
        g.fillRoundedRectangle(glass, 2.5f);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.drawRoundedRectangle(glass, 2.5f, 1.5f);
        return;
    }

    const float contrastNorm = std::clamp(snap_.lcdContrast / 16.0f, 0.15f, 1.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xffa4cf3e), glass.getX(), glass.getY(),
                                           juce::Colour(0xff84b029), glass.getX(), glass.getBottom(), false));
    g.fillRoundedRectangle(glass, 2.5f);

    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.16f), glass.getX(), glass.getY(),
                                           juce::Colours::transparentWhite, glass.getX(), glass.getY() + 14.0f, false));
    g.fillRoundedRectangle(glass.withHeight(14.0f), 2.5f);

    auto inner = glass.reduced(7.0f, 6.0f);
    const float cellW = inner.getWidth() / 40.0f;
    const float rowH = inner.getHeight() * 0.48f;

    const juce::Colour ghostCell = juce::Colour(0xff1b2b0a).withAlpha(0.08f + contrastNorm * 0.06f);
    for (int r = 0; r < 2; ++r)
    {
        const float y = inner.getY() + (r == 0 ? 0.0f : inner.getHeight() - rowH);
        for (int c = 0; c < 40; ++c)
        {
            g.setColour(ghostCell);
            g.fillRect(inner.getX() + c * cellW + 0.6f, y + 1.0f, cellW - 1.4f, rowH - 2.0f);
        }
    }

    g.setFont(N1080LookAndFeel::lcdFont(std::min(16.0f, cellW * 1.62f)));
    const juce::Colour shadowCol = juce::Colour(0xff2c4212).withAlpha(0.28f);
    const juce::Colour pixelCol  = juce::Colour(0xff102006).withAlpha(0.68f + contrastNorm * 0.32f);

    auto drawRow = [&](const std::string& line, float y)
    {
        for (int c = 0; c < 40 && c < static_cast<int>(line.size()); ++c)
        {
            const char ch = line[static_cast<size_t>(c)];
            if (ch == ' ') continue;
            juce::String s = juce::String::charToString(static_cast<juce::juce_wchar>(ch));
            auto cell = juce::Rectangle<float>(inner.getX() + c * cellW, y, cellW, rowH);
            g.setColour(shadowCol);
            g.drawText(s, cell.translated(0.8f, 1.0f).toNearestInt(), juce::Justification::centred, false);
            g.setColour(pixelCol);
            g.drawText(s, cell.toNearestInt(), juce::Justification::centred, false);
        }
    };

    drawRow(snap_.lcdLine1, inner.getY());
    drawRow(snap_.lcdLine2, inner.getY() + inner.getHeight() - rowH);

    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.drawRoundedRectangle(glass.reduced(0.5f), 2.5f, 1.8f);
}

// ============================================================================
// VirtualKeyboardStrip — Playable 5-octave keyboard in matching rack cheeks
// ============================================================================
bool VirtualKeyboardStrip::isBlackKey(int note) noexcept
{
    const int n = note % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

juce::Rectangle<float> VirtualKeyboardStrip::keyBedBounds() const noexcept
{
    auto b = getLocalBounds().toFloat();
    return { b.getX() + kSidePad, b.getY() + 4.0f, b.getWidth() - kSidePad * 2.0f, b.getHeight() - 8.0f };
}

void VirtualKeyboardStrip::paint(juce::Graphics& g)
{
    auto full = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff0b0d11));
    g.fillRect(full);

    // Matching anodized metallic side cheeks aligned with rack ears
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff23262d), 0.0f, 0.0f, juce::Colour(0xff13151a), kSidePad, 0.0f, false));
    g.fillRect(full.withWidth(kSidePad));
    g.fillRect(full.withLeft(full.getRight() - kSidePad));
    g.setColour(juce::Colour(0xff353b46));
    g.drawHorizontalLine(0, 0.0f, full.getWidth());

    auto area = keyBedBounds();
    int whiteCount = 0;
    for (int n = kStartNote; n < kStartNote + kNumKeys; ++n)
        if (!isBlackKey(n)) ++whiteCount;

    const float whiteW = area.getWidth() / static_cast<float>(whiteCount);
    const float h = area.getHeight();

    // White keys
    int wi = 0;
    for (int n = kStartNote; n < kStartNote + kNumKeys; ++n)
    {
        if (isBlackKey(n)) continue;
        auto r = juce::Rectangle<float>(area.getX() + wi * whiteW, area.getY(), whiteW - 1.0f, h);
        const bool down = (n == heldNote_);
        g.setGradientFill(juce::ColourGradient(down ? juce::Colour(0xffeab354) : juce::Colour(0xffe6e9ef),
                                               r.getX(), r.getY(),
                                               down ? juce::Colour(0xffc2892a) : juce::Colour(0xffc9ced8),
                                               r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle(r, 2.0f);
        g.setColour(juce::Colour(0xff14171c));
        g.drawRoundedRectangle(r, 2.0f, 0.8f);
        if ((n % 12) == 0)
        {
            g.setColour(juce::Colour(0xff5a6270));
            g.setFont(N1080LookAndFeel::uiFont(8.5f, true));
            g.drawText("C" + juce::String((n / 12) - 1), r.removeFromBottom(14.0f).toNearestInt(), juce::Justification::centred);
        }
        ++wi;
    }

    // Black keys
    wi = 0;
    for (int n = kStartNote; n < kStartNote + kNumKeys; ++n)
    {
        if (!isBlackKey(n)) { ++wi; continue; }
        const float bw = whiteW * 0.62f;
        auto r = juce::Rectangle<float>(area.getX() + wi * whiteW - bw * 0.5f, area.getY(), bw, h * 0.60f);
        const bool down = (n == heldNote_);
        g.setGradientFill(juce::ColourGradient(down ? juce::Colour(0xffeab354) : juce::Colour(0xff2c303a),
                                               r.getX(), r.getY(),
                                               down ? juce::Colour(0xffb57b1f) : juce::Colour(0xff0d0f13),
                                               r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle(r, 2.0f);
        g.setColour(juce::Colours::black);
        g.drawRoundedRectangle(r, 2.0f, 0.8f);
    }

    // Subtle keybed felt strip shadow at top
    g.setColour(juce::Colour(0xff6b1d1d).withAlpha(0.75f));
    g.fillRect(area.getX(), area.getY(), area.getWidth(), 2.0f);
}

int VirtualKeyboardStrip::hitTestNote(juce::Point<int> pt, int& outVelocity) const
{
    auto area = keyBedBounds();
    if (!area.contains(pt.toFloat())) return -1;

    int whiteCount = 0;
    for (int n = kStartNote; n < kStartNote + kNumKeys; ++n)
        if (!isBlackKey(n)) ++whiteCount;
    const float whiteW = area.getWidth() / static_cast<float>(whiteCount);
    const float h = area.getHeight();

    int wi = 0;
    for (int n = kStartNote; n < kStartNote + kNumKeys; ++n)
    {
        if (!isBlackKey(n)) { ++wi; continue; }
        const float bw = whiteW * 0.62f;
        auto r = juce::Rectangle<float>(area.getX() + wi * whiteW - bw * 0.5f, area.getY(), bw, h * 0.60f);
        if (r.contains(pt.toFloat()))
        {
            outVelocity = std::clamp(static_cast<int>(50.0f + ((pt.y - r.getY()) / r.getHeight()) * 77.0f), 32, 127);
            return n;
        }
    }

    wi = 0;
    for (int n = kStartNote; n < kStartNote + kNumKeys; ++n)
    {
        if (isBlackKey(n)) continue;
        auto r = juce::Rectangle<float>(area.getX() + wi * whiteW, area.getY(), whiteW, h);
        if (r.contains(pt.toFloat()))
        {
            outVelocity = std::clamp(static_cast<int>(45.0f + ((pt.y - r.getY()) / r.getHeight()) * 82.0f), 28, 127);
            return n;
        }
        ++wi;
    }
    return -1;
}

void VirtualKeyboardStrip::mouseDown(const juce::MouseEvent& e)
{
    int vel = 100;
    const int n = hitTestNote(e.getPosition(), vel);
    if (n >= 0) { heldNote_ = n; if (onNoteOn) onNoteOn(n, vel); repaint(); }
}

void VirtualKeyboardStrip::mouseDrag(const juce::MouseEvent& e)
{
    int vel = 100;
    const int n = hitTestNote(e.getPosition(), vel);
    if (n >= 0 && n != heldNote_)
    {
        if (heldNote_ >= 0 && onNoteOff) onNoteOff(heldNote_);
        heldNote_ = n;
        if (onNoteOn) onNoteOn(n, vel);
        repaint();
    }
}

void VirtualKeyboardStrip::mouseUp(const juce::MouseEvent&)
{
    if (heldNote_ >= 0) { if (onNoteOff) onNoteOff(heldNote_); heldNote_ = -1; repaint(); }
}

// ============================================================================
// DeepEditorDrawer — Matching 2U Hardware Programmer Bay (clean, zero clutter)
// ============================================================================
DeepEditorDrawer::DeepEditorDrawer(N1080AudioProcessor& proc) : proc_(proc)
{
    for (int i = 0; i < 4; ++i)
    {
        toneTabs_[static_cast<size_t>(i)].setButtonText("TONE " + juce::String(i + 1));
        toneTabs_[static_cast<size_t>(i)].onClick = [this, i] { proc_.setActiveTone(i); };
        addAndMakeVisible(toneTabs_[static_cast<size_t>(i)]);
    }

    const auto& rom = WaveRom::instance();
    for (int i = 0; i < kNumRomWaves; ++i)
    {
        const auto& w = rom.getWave(i);
        waveBox_.addItem(juce::String(i + 1).paddedLeft('0', 3) + "  " + juce::String(w.name).trim() + "  [" + juce::String(w.group).trim() + "]", i + 1);
    }
    waveBox_.onChange = [this] {
        if (syncing_) return;
        const int idx = waveBox_.getSelectedId() - 1;
        proc_.modifySynthState([idx](JV1080Engine& e, PanelController& pc) {
            e.getCurrentPatch().tones[static_cast<size_t>(pc.getActiveTone())].waveIndex = std::clamp(idx, 0, kNumRomWaves - 1);
        });
    };
    addAndMakeVisible(waveBox_);

    srcSlotBox_.addItem("ROM", 1);
    srcSlotBox_.addItem("PCM", 2);
    srcSlotBox_.addItem("EXP-A", 3);
    srcSlotBox_.addItem("EXP-B", 4);
    srcSlotBox_.addItem("EXP-C", 5);
    srcSlotBox_.addItem("EXP-D", 6);
    srcSlotBox_.onChange = [this] {
        if (syncing_) return;
        const int slot = srcSlotBox_.getSelectedId() - 2;
        proc_.modifySynthState([slot](JV1080Engine& e, PanelController& pc) {
            auto& tn = e.getCurrentPatch().tones[static_cast<size_t>(pc.getActiveTone())];
            tn.userSampleSlot = std::clamp(slot, -1, kNumSampleSlots - 1);
            tn.userSampleProgram = 0;
        });
    };
    addAndMakeVisible(srcSlotBox_);

    for (int i = 0; i < 5; ++i)
        filterBox_.addItem(getFilterTypeName(static_cast<FilterType>(i)), i + 1);
    filterBox_.onChange = [this] {
        if (syncing_) return;
        const int idx = filterBox_.getSelectedId() - 1;
        proc_.modifySynthState([idx](JV1080Engine& e, PanelController& pc) {
            e.getCurrentPatch().tones[static_cast<size_t>(pc.getActiveTone())].filterType = static_cast<FilterType>(std::clamp(idx, 0, 4));
        });
    };
    addAndMakeVisible(filterBox_);

    static constexpr const char* kShortStructs[10] = {
        "01: Parallel (T1 + T2)",
        "02: Mix > Boost > TVF1",
        "03: Serial TVF1 > Boost > TVF2",
        "04: Dual TVF > Boost > TVA2",
        "05: RingMod + Parallel T2",
        "06: RingMod > Boost > TVF1",
        "07: TVF1 x WG2 > TVF2",
        "08: TVF1 x TVF2 > Boost",
        "09: Post-TVA RingMod + Dry",
        "10: Post-TVA RingMod > Boost"
    };
    for (int i = 0; i < 10; ++i)
        struct12Box_.addItem(kShortStructs[i], i + 1);
    struct12Box_.onChange = [this] {
        if (syncing_) return;
        const int s = struct12Box_.getSelectedId();
        proc_.modifySynthState([s](JV1080Engine& e, PanelController&) {
            e.getCurrentPatch().structure12 = std::clamp(s, 1, 10);
        });
    };
    addAndMakeVisible(struct12Box_);

    for (int i = 0; i < 4; ++i)
        boost12Box_.addItem("+" + juce::String(i * 6) + " dB", i + 1);
    boost12Box_.onChange = [this] {
        if (syncing_) return;
        const int b = boost12Box_.getSelectedId() - 1;
        proc_.modifySynthState([b](JV1080Engine& e, PanelController&) {
            e.getCurrentPatch().booster12 = std::clamp(b, 0, 3);
        });
    };
    addAndMakeVisible(boost12Box_);

    for (int i = 0; i < kNumEfxTypes; ++i)
        efxBox_.addItem(juce::String(getEfxTypeName(i)).trim(), i + 1);
    efxBox_.onChange = [this] {
        if (syncing_) return;
        const int t = efxBox_.getSelectedId() - 1;
        proc_.modifySynthState([t](JV1080Engine& e, PanelController&) {
            e.getCurrentPatch().efx.type = std::clamp(t, 0, kNumEfxTypes - 1);
        });
        repaint();
    };
    addAndMakeVisible(efxBox_);

    for (int i = 0; i < 8; ++i)
        revTypeBox_.addItem(juce::String(getReverbTypeName(static_cast<ReverbType>(i))).trim(), i + 1);
    revTypeBox_.onChange = [this] {
        if (syncing_) return;
        const int r = revTypeBox_.getSelectedId() - 1;
        proc_.modifySynthState([r](JV1080Engine& e, PanelController&) {
            e.getCurrentPatch().reverb.type = static_cast<ReverbType>(std::clamp(r, 0, 7));
        });
    };
    addAndMakeVisible(revTypeBox_);

    fxmBtn_.setClickingTogglesState(true);
    fxmBtn_.onClick = [this] {
        if (syncing_) return;
        const bool on = fxmBtn_.getToggleState();
        proc_.modifySynthState([on](JV1080Engine& e, PanelController& pc) {
            e.getCurrentPatch().tones[static_cast<size_t>(pc.getActiveTone())].fxmOn = on;
        });
    };
    addAndMakeVisible(fxmBtn_);

    styleSlider(sCoarse_, -48, 48, 1.0, nbundle::theme::kSky);
    styleSlider(sFine_, -50, 50, 1.0, nbundle::theme::kSky);
    styleSlider(sFxmDepth_, 0, 16, 1.0, nbundle::theme::kCoral);

    styleSlider(sCutoff_, 0, 127, 1.0, nbundle::theme::kEmerald);
    styleSlider(sReso_, 0, 127, 1.0, nbundle::theme::kEmerald);
    styleSlider(sEnvDepth_, -63, 63, 1.0, nbundle::theme::kEmerald);
    styleSlider(sLevel_, 0, 127, 1.0, nbundle::theme::kGold);
    styleSlider(sPan_, -64, 63, 1.0, nbundle::theme::kGold);

    styleSlider(sAtt_, 0, 127, 1.0, nbundle::theme::kGold);
    styleSlider(sDec_, 0, 127, 1.0, nbundle::theme::kGold);
    styleSlider(sSus_, 0, 127, 1.0, nbundle::theme::kGold);
    styleSlider(sRel_, 0, 127, 1.0, nbundle::theme::kGold);

    styleSlider(sEfxP1_, 0, 127, 1.0, nbundle::theme::kSky);
    styleSlider(sEfxP2_, 0, 127, 1.0, nbundle::theme::kSky);
    styleSlider(sEfxP3_, 0, 127, 1.0, nbundle::theme::kSky);
    styleSlider(sEfxP4_, 0, 127, 1.0, nbundle::theme::kSky);
    styleSlider(sEfxMix_, 0, 127, 1.0, nbundle::theme::kGold);
    styleSlider(sChoLvl_, 0, 127, 1.0, nbundle::theme::kEmerald);
    styleSlider(sRevLvl_, 0, 127, 1.0, nbundle::theme::kAmber);

    auto wire = [&](juce::Slider& s, auto setter) {
        s.onValueChange = [this, &s, setter] {
            if (syncing_) return;
            const int v = static_cast<int>(std::lround(s.getValue()));
            proc_.modifySynthState([v, setter](JV1080Engine& e, PanelController& pc) {
                setter(e.getCurrentPatch(), pc.getActiveTone(), v);
            });
            repaint();
        };
    };

    wire(sCutoff_,   [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].cutoff = v; });
    wire(sReso_,     [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].resonance = v; });
    wire(sEnvDepth_, [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].tvfEnvDepth = v; });
    wire(sLevel_,    [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].level = v; });
    wire(sPan_,      [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].pan = v; });
    wire(sCoarse_,   [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].coarseTune = v; });
    wire(sFine_,     [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].fineTune = v; });
    wire(sAtt_,      [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].tvaEnv.t1 = v; });
    wire(sDec_,      [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].tvaEnv.t2 = v; });
    wire(sSus_,      [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].tvaEnv.l3 = v; });
    wire(sRel_,      [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].tvaEnv.t4 = v; });
    wire(sFxmDepth_, [](PatchData& p, int t, int v) { p.tones[static_cast<size_t>(t)].fxmDepth = v; });
    wire(sEfxMix_,   [](PatchData& p, int,   int v) { p.efx.mix = v; });
    wire(sChoLvl_,   [](PatchData& p, int,   int v) { p.chorus.level = v; });
    wire(sRevLvl_,   [](PatchData& p, int,   int v) { p.reverb.level = v; });
    wire(sEfxP1_,    [](PatchData& p, int,   int v) { p.efx.param1 = v; });
    wire(sEfxP2_,    [](PatchData& p, int,   int v) { p.efx.param2 = v; });
    wire(sEfxP3_,    [](PatchData& p, int,   int v) { p.efx.param3 = v; });
    wire(sEfxP4_,    [](PatchData& p, int,   int v) { p.efx.param4 = v; });
}

void DeepEditorDrawer::styleSlider(juce::Slider& s, double minV, double maxV, double step, juce::Colour accent)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 44, 14);
    s.setRange(minV, maxV, step);
    s.setColour(juce::Slider::rotarySliderFillColourId, accent);
    s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    s.setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffcfd5df));
    addAndMakeVisible(s);
}

void DeepEditorDrawer::refreshFromState(const PanelSnapshot& snap, const PatchData& patch)
{
    snap_ = snap;
    patch_ = patch;
    syncing_ = true;

    const auto& t = patch_.tones[static_cast<size_t>(std::clamp(snap_.activeTone, 0, 3))];
    for (int i = 0; i < 4; ++i)
    {
        const bool isAct = (i == snap_.activeTone);
        const bool isOn  = patch_.tones[static_cast<size_t>(i)].enabled;
        toneTabs_[static_cast<size_t>(i)].setToggleState(isAct, juce::dontSendNotification);
        toneTabs_[static_cast<size_t>(i)].setButtonText(isOn ? ("T" + juce::String(i + 1) + " ON") : ("T" + juce::String(i + 1)));
    }

    waveBox_.setSelectedId(t.waveIndex + 1, juce::dontSendNotification);
    srcSlotBox_.setSelectedId(std::clamp(t.userSampleSlot + 2, 1, 6), juce::dontSendNotification);
    filterBox_.setSelectedId(static_cast<int>(t.filterType) + 1, juce::dontSendNotification);
    struct12Box_.setSelectedId(std::clamp(patch_.structure12, 1, 10), juce::dontSendNotification);
    boost12Box_.setSelectedId(std::clamp(patch_.booster12, 0, 3) + 1, juce::dontSendNotification);
    efxBox_.setSelectedId(std::clamp(patch_.efx.type, 0, kNumEfxTypes - 1) + 1, juce::dontSendNotification);
    revTypeBox_.setSelectedId(static_cast<int>(patch_.reverb.type) + 1, juce::dontSendNotification);
    fxmBtn_.setToggleState(t.fxmOn, juce::dontSendNotification);

    sCutoff_.setValue(t.cutoff, juce::dontSendNotification);
    sReso_.setValue(t.resonance, juce::dontSendNotification);
    sEnvDepth_.setValue(t.tvfEnvDepth, juce::dontSendNotification);
    sLevel_.setValue(t.level, juce::dontSendNotification);
    sPan_.setValue(t.pan, juce::dontSendNotification);
    sCoarse_.setValue(t.coarseTune, juce::dontSendNotification);
    sFine_.setValue(t.fineTune, juce::dontSendNotification);
    sAtt_.setValue(t.tvaEnv.t1, juce::dontSendNotification);
    sDec_.setValue(t.tvaEnv.t2, juce::dontSendNotification);
    sSus_.setValue(t.tvaEnv.l3, juce::dontSendNotification);
    sRel_.setValue(t.tvaEnv.t4, juce::dontSendNotification);
    sFxmDepth_.setValue(t.fxmDepth, juce::dontSendNotification);
    sEfxMix_.setValue(patch_.efx.mix, juce::dontSendNotification);
    sChoLvl_.setValue(patch_.chorus.level, juce::dontSendNotification);
    sRevLvl_.setValue(patch_.reverb.level, juce::dontSendNotification);
    sEfxP1_.setValue(patch_.efx.param1, juce::dontSendNotification);
    sEfxP2_.setValue(patch_.efx.param2, juce::dontSendNotification);
    sEfxP3_.setValue(patch_.efx.param3, juce::dontSendNotification);
    sEfxP4_.setValue(patch_.efx.param4, juce::dontSendNotification);

    syncing_ = false;
    repaint();
}

void DeepEditorDrawer::drawStructureDiagram(juce::Graphics& g, juce::Rectangle<float> area, int structure, int booster) const
{
    nbundle::theme::drawOledFrame(g, area, nbundle::theme::kGold, 5.0f);
    auto r = area.reduced(7.0f, 5.0f);

    g.setColour(nbundle::theme::kGold);
    g.setFont(N1080LookAndFeel::uiFont(8.5f, true));
    g.drawFittedText("STRUCT " + juce::String(structure).paddedLeft('0', 2) + "  BST +" + juce::String(booster * 6) + " dB",
                     r.removeFromTop(14.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);

    const float y1 = r.getY() + r.getHeight() * 0.30f;
    const float y2 = r.getY() + r.getHeight() * 0.74f;
    const float x0 = r.getX() + 1.0f;
    const float bw = 32.0f, bh = 19.0f;
    const float stepX = (r.getWidth() - bw - 2.0f) / 3.0f;

    auto drawBlock = [&](float x, float y, const juce::String& name, juce::Colour col) {
        juce::Rectangle<float> box(x, y - bh * 0.5f, bw, bh);
        g.setColour(col.withAlpha(0.16f));
        g.fillRoundedRectangle(box, 3.0f);
        g.setColour(col.withAlpha(0.9f));
        g.drawRoundedRectangle(box, 3.0f, 1.0f);
        g.setFont(N1080LookAndFeel::uiFont(7.8f, true));
        g.drawFittedText(name, box.toNearestInt(), juce::Justification::centred, 1, 0.75f);
    };

    const bool hasRing = (structure >= 5);
    const bool hasBoost = (structure == 2 || structure == 3 || structure == 4 || structure == 6 || structure == 8 || structure == 10);

    g.setColour(juce::Colour(0xff5b6578));
    g.drawLine(x0 + bw, y1, x0 + stepX, y1, 1.2f);
    g.drawLine(x0 + bw, y2, x0 + stepX, y2, 1.2f);
    g.drawLine(x0 + stepX + bw, y1, x0 + stepX * 2.0f, y1, 1.2f);
    g.drawLine(x0 + stepX + bw, y2, x0 + stepX * 2.0f, y2, 1.2f);
    if (structure >= 2)
        g.drawLine(x0 + stepX + bw * 0.5f, y1 + bh * 0.5f, x0 + stepX + bw * 0.5f, y2 - bh * 0.5f, 1.2f);

    g.setColour(nbundle::theme::kGold.withAlpha(0.85f));
    g.drawLine(x0 + stepX * 2.0f + bw, y1, x0 + stepX * 3.0f, (y1 + y2) * 0.5f, 1.3f);
    g.drawLine(x0 + stepX * 2.0f + bw, y2, x0 + stepX * 3.0f, (y1 + y2) * 0.5f, 1.3f);

    drawBlock(x0, y1, "WG1", nbundle::theme::kSky);
    drawBlock(x0, y2, "WG2", nbundle::theme::kSky);
    drawBlock(x0 + stepX, y1, "TVF1", nbundle::theme::kEmerald);
    drawBlock(x0 + stepX, y2, (structure == 2 || structure == 6) ? (hasRing ? "RING" : "MIX") : "TVF2",
              hasRing ? nbundle::theme::kCoral : nbundle::theme::kEmerald);
    drawBlock(x0 + stepX * 2.0f, y1, "TVA1", nbundle::theme::kGold);
    drawBlock(x0 + stepX * 2.0f, y2, hasBoost ? "BST+" : "TVA2", hasBoost ? nbundle::theme::kAmber : nbundle::theme::kGold);
    drawBlock(x0 + stepX * 3.0f, (y1 + y2) * 0.5f, hasRing ? "RM" : "OUT", nbundle::theme::kGoldBright);
}

void DeepEditorDrawer::drawEnvelopePlot(juce::Graphics& g, juce::Rectangle<float> area, const JVEnvelope& env,
                                        juce::Colour col, const juce::String& title) const
{
    nbundle::theme::drawOledFrame(g, area, col, 5.0f);
    auto r = area.reduced(8.0f, 5.0f);

    // Subtle OLED gridlines
    g.setColour(juce::Colours::white.withAlpha(0.045f));
    g.drawHorizontalLine(static_cast<int>(r.getCentreY()), r.getX(), r.getRight());
    g.drawVerticalLine(static_cast<int>(r.getX() + r.getWidth() * 0.33f), r.getY() + 12.0f, r.getBottom());
    g.drawVerticalLine(static_cast<int>(r.getX() + r.getWidth() * 0.66f), r.getY() + 12.0f, r.getBottom());

    g.setColour(col);
    g.setFont(N1080LookAndFeel::uiFont(8.5f, true));
    g.drawText(title, r.removeFromTop(12.0f).toNearestInt(), juce::Justification::centredLeft);

    const float x0 = r.getX();
    const float w = r.getWidth();
    const float yBot = r.getBottom() - 1.0f;
    const float h = r.getHeight() - 3.0f;

    const float x1 = x0 + w * (0.05f + (env.t1 / 127.0f) * 0.24f);
    const float x2 = x1 + w * (0.08f + (env.t2 / 127.0f) * 0.22f);
    const float x3 = x2 + w * 0.22f;
    const float x4 = std::min(r.getRight(), x3 + w * (0.08f + (env.t4 / 127.0f) * 0.22f));

    const float y1 = yBot - (env.l1 / 127.0f) * h;
    const float y2 = yBot - (env.l2 / 127.0f) * h;
    const float y3 = yBot - (env.l3 / 127.0f) * h;

    // Subtle filled gradient under envelope curve
    juce::Path fill;
    fill.startNewSubPath(x0, yBot);
    fill.lineTo(x1, y1);
    fill.lineTo(x2, y2);
    fill.lineTo(x3, y3);
    fill.lineTo(x4, yBot);
    fill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(col.withAlpha(0.18f), x0, r.getY(),
                                           col.withAlpha(0.01f), x0, yBot, false));
    g.fillPath(fill);

    juce::Path stroke;
    stroke.startNewSubPath(x0, yBot);
    stroke.lineTo(x1, y1);
    stroke.lineTo(x2, y2);
    stroke.lineTo(x3, y3);
    stroke.lineTo(x4, yBot);
    nbundle::theme::drawGlowingPath(g, stroke, col, 1.7f, 0.25f);

    // Crisp node dots
    g.setColour(col.brighter(0.4f));
    for (auto pt : { juce::Point<float>(x1, y1), juce::Point<float>(x2, y2), juce::Point<float>(x3, y3) })
        g.fillEllipse(pt.x - 2.2f, pt.y - 2.2f, 4.4f, 4.4f);
}

void DeepEditorDrawer::paint(juce::Graphics& g)
{
    auto rf = getLocalBounds().toFloat();

    // Matching brushed-aluminum anodized 2U hardware programmer chassis
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1e2127), rf.getX(), rf.getY(),
                                           juce::Colour(0xff131519), rf.getX(), rf.getBottom(), false));
    g.fillRect(rf);

    g.setColour(juce::Colours::white.withAlpha(0.016f));
    for (int y = 2; y < getHeight(); y += 3)
        g.drawHorizontalLine(y, 28.0f, rf.getRight() - 28.0f);

    g.setColour(juce::Colour(0xff3c424e));
    g.drawHorizontalLine(0, 0.0f, rf.getWidth());
    g.setColour(juce::Colours::black);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, rf.getWidth());

    // Matching left & right 28px rack ears -> seamless 4U dual-rack studio unit
    drawRackEarStrip(g, rf.withWidth(28.0f), true);
    drawRackEarStrip(g, rf.withLeft(rf.getRight() - 28.0f), false);

    // 3 Recessed Studio Bays inside the 908 px main chassis (x = 36..944)
    auto drawBay = [&](juce::Rectangle<float> r, const juce::String& hdr) {
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff161920), r.getX(), r.getY(),
                                               juce::Colour(0xff111319), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(juce::Colour(0xff2c323e));
        g.drawRoundedRectangle(r, 5.0f, 1.0f);

        g.setColour(juce::Colour(0xffd49e44));
        g.setFont(N1080LookAndFeel::uiFont(9.0f, true));
        g.drawFittedText(hdr, static_cast<int>(r.getX() + 10), static_cast<int>(r.getY() + 6), static_cast<int>(r.getWidth() - 20), 14, juce::Justification::centredLeft, 1, 0.85f);
        g.setColour(juce::Colour(0xff262c37));
        g.drawHorizontalLine(static_cast<int>(r.getY() + 22), r.getX() + 8.0f, r.getRight() - 8.0f);
    };

    const float bayY = 10.0f;
    const float bayH = rf.getHeight() - 20.0f;
    juce::Rectangle<float> b1(36.0f, bayY, 296.0f, bayH);
    juce::Rectangle<float> b2(340.0f, bayY, 354.0f, bayH);
    juce::Rectangle<float> b3(702.0f, bayY, 242.0f, bayH);

    drawBay(b1, "TONE GENERATOR  /  10-STRUCTURE");
    drawBay(b2, "TVF FILTER  /  TVA AMP  /  ENVELOPES");
    drawBay(b3, "40-EFX  /  CHORUS  /  REVERB");

    // Structure OLED diagram inside Bay 1
    drawStructureDiagram(g, { b1.getX() + 8.0f, b1.getBottom() - 114.0f, 168.0f, 106.0f },
                         patch_.structure12, patch_.booster12);

    // Dual Envelope OLED plots inside Bay 2
    const auto& tn = patch_.tones[static_cast<size_t>(std::clamp(snap_.activeTone, 0, 3))];
    drawEnvelopePlot(g, { b2.getX() + 8.0f, b2.getY() + 102.0f, 165.0f, 66.0f }, tn.tvfEnv, nbundle::theme::kEmerald, "TVF ENVELOPE");
    drawEnvelopePlot(g, { b2.getX() + 181.0f, b2.getY() + 102.0f, 165.0f, 66.0f }, tn.tvaEnv, nbundle::theme::kGold, "TVA ENVELOPE");

    // Unified crisp uppercase knob labels
    g.setColour(juce::Colour(0xff9aa3b2));
    g.setFont(N1080LookAndFeel::uiFont(8.0f, true));
    auto lbl = [&](const juce::Slider& s, const juce::String& name) {
        auto r = s.getBounds();
        g.drawFittedText(name, r.getX() - 4, r.getY() - 12, r.getWidth() + 8, 12, juce::Justification::centred, 1, 0.72f);
    };
    lbl(sCoarse_, "COARSE"); lbl(sFine_, "FINE"); lbl(sFxmDepth_, "FXM DEPTH");
    lbl(sCutoff_, "CUTOFF"); lbl(sReso_, "RESO"); lbl(sEnvDepth_, "ENV DEP");
    lbl(sLevel_, "LEVEL");   lbl(sPan_, "PAN");
    lbl(sAtt_, "ATTACK");    lbl(sDec_, "DECAY"); lbl(sSus_, "SUSTAIN"); lbl(sRel_, "RELEASE");
    lbl(sEfxP1_, juce::String(getEfxParamName(patch_.efx.type, 0)).trim().toUpperCase());
    lbl(sEfxP2_, juce::String(getEfxParamName(patch_.efx.type, 1)).trim().toUpperCase());
    lbl(sEfxP3_, juce::String(getEfxParamName(patch_.efx.type, 2)).trim().toUpperCase());
    lbl(sEfxP4_, juce::String(getEfxParamName(patch_.efx.type, 3)).trim().toUpperCase());
    lbl(sEfxMix_, "EFX MIX"); lbl(sChoLvl_, "CHORUS"); lbl(sRevLvl_, "REVERB");
}

void DeepEditorDrawer::resized()
{
    const int bayY = 10;

    // ---- Bay 1: Tone Generator & Structure (x = 36..332) ----
    const int b1X = 44;
    for (int i = 0; i < 4; ++i)
        toneTabs_[static_cast<size_t>(i)].setBounds(b1X + i * 56, bayY + 29, 52, 22);
    fxmBtn_.setBounds(b1X + 226, bayY + 29, 54, 22);

    waveBox_.setBounds(b1X, bayY + 58, 204, 23);
    srcSlotBox_.setBounds(b1X + 208, bayY + 58, 72, 23);

    struct12Box_.setBounds(b1X, bayY + 86, 204, 23);
    boost12Box_.setBounds(b1X + 208, bayY + 86, 72, 23);

    // 3 knobs beside the 168px Structure OLED diagram
    sCoarse_.setBounds(b1X + 172, bayY + 130, 52, 48);
    sFine_.setBounds(b1X + 228,   bayY + 130, 52, 48);
    sFxmDepth_.setBounds(b1X + 200, bayY + 190, 52, 46);

    // ---- Bay 2: TVF / TVA / Envelopes (x = 340..694) ----
    const int b2X = 348;
    filterBox_.setBounds(b2X, bayY + 46, 58, 23);
    const int fKnobX = b2X + 64;
    const int fStep = 55;
    sCutoff_.setBounds(fKnobX,               bayY + 38, 53, 52);
    sReso_.setBounds(fKnobX + fStep,         bayY + 38, 53, 52);
    sEnvDepth_.setBounds(fKnobX + fStep * 2, bayY + 38, 53, 52);
    sLevel_.setBounds(fKnobX + fStep * 3,    bayY + 38, 53, 52);
    sPan_.setBounds(fKnobX + fStep * 4,      bayY + 38, 53, 52);

    // 4 ADSR knobs aligned below dual OLED Envelope Plots
    const int eStep = 84;
    sAtt_.setBounds(b2X + 10,             bayY + 184, 64, 52);
    sDec_.setBounds(b2X + 10 + eStep,     bayY + 184, 64, 52);
    sSus_.setBounds(b2X + 10 + eStep * 2, bayY + 184, 64, 52);
    sRel_.setBounds(b2X + 10 + eStep * 3, bayY + 184, 64, 52);

    // ---- Bay 3: 40-EFX / Chorus / Reverb (x = 702..944) ----
    const int b3X = 710;
    efxBox_.setBounds(b3X, bayY + 29, 140, 23);
    revTypeBox_.setBounds(b3X + 144, bayY + 29, 82, 23);

    const int pStep = 56;
    sEfxP1_.setBounds(b3X,             bayY + 74, 54, 56);
    sEfxP2_.setBounds(b3X + pStep,     bayY + 74, 54, 56);
    sEfxP3_.setBounds(b3X + pStep * 2, bayY + 74, 54, 56);
    sEfxP4_.setBounds(b3X + pStep * 3, bayY + 74, 54, 56);

    const int mStep = 75;
    sEfxMix_.setBounds(b3X + 1,             bayY + 162, 72, 60);
    sChoLvl_.setBounds(b3X + 1 + mStep,     bayY + 162, 72, 60);
    sRevLvl_.setBounds(b3X + 1 + mStep * 2, bayY + 162, 72, 60);
}

// ============================================================================
// N1080AudioProcessorEditor — Exact 2U Hardware Rack + nSynth Preset Browser
// ============================================================================
N1080AudioProcessorEditor::N1080AudioProcessorEditor(N1080AudioProcessor& p)
    : AudioProcessorEditor(&p), proc_(p)
{
    setLookAndFeel(&lnf_);
    setWantsKeyboardFocus(true);

    // ---- Top Slim Utility Bar with nSynth-style < [PresetDisplay] > ----
    prevPresetBtn_.setTooltip("Previous Preset");
    prevPresetBtn_.onClick = [this] { stepPreset(-1); };
    addAndMakeVisible(prevPresetBtn_);

    presetDisplay_.onClick = [this] { openPresetBrowserOverlay(); };
    addAndMakeVisible(presetDisplay_);

    nextPresetBtn_.setTooltip("Next Preset");
    nextPresetBtn_.onClick = [this] { stepPreset(+1); };
    addAndMakeVisible(nextPresetBtn_);

    abBtn_.onClick = [this] { proc_.toggleAB(); };
    addAndMakeVisible(abBtn_);

    chipBtn_.setClickingTogglesState(true);
    chipBtn_.setToggleState(proc_.getSystemCopy().vintageDac, juce::dontSendNotification);
    chipBtn_.onClick = [this] {
        const bool on = chipBtn_.getToggleState();
        proc_.modifySynthState([on](JV1080Engine& e, PanelController& pc) {
            e.getSystem().vintageDac = on;
            pc.setStatusFlash(on ? "CHIP: XP-32k SILICON (18-BIT)" : "CHIP: HI-RES 64-BIT FLOAT");
        });
    };
    addAndMakeVisible(chipBtn_);

    importBtn_.onClick = [this] { openImportExportMenu(); };
    addAndMakeVisible(importBtn_);

    deepEditBtn_.setClickingTogglesState(true);
    deepEditBtn_.setToggleState(proc_.showDeepEditor.load(), juce::dontSendNotification);
    deepEditBtn_.onClick = [this] {
        proc_.showDeepEditor.store(deepEditBtn_.getToggleState());
        updateWindowDimensions();
    };
    addAndMakeVisible(deepEditBtn_);

    keysBtn_.setClickingTogglesState(true);
    keysBtn_.setToggleState(proc_.showKeyboard.load(), juce::dontSendNotification);
    keysBtn_.onClick = [this] {
        proc_.showKeyboard.store(keysBtn_.getToggleState());
        updateWindowDimensions();
    };
    addAndMakeVisible(keysBtn_);

    scaleBox_.addItem("75%", 75);
    scaleBox_.addItem("100%", 100);
    scaleBox_.addItem("125%", 125);
    scaleBox_.setSelectedId(static_cast<int>(std::lround(proc_.uiScale.load() * 100.0f)), juce::dontSendNotification);
    scaleBox_.onChange = [this] {
        const float sc = std::clamp(scaleBox_.getSelectedId() / 100.0f, 0.75f, 1.25f);
        proc_.uiScale.store(sc);
        setScaleFactor(sc);
        updateWindowDimensions();
    };
    addAndMakeVisible(scaleBox_);

    // ---- 2U Hardware Faceplate Components ----
    lcd_ = std::make_unique<BacklitLcd40x2>();
    addAndMakeVisible(*lcd_);

    valueDial_ = std::make_unique<ValueJogDial>();
    valueDial_->onStep = [this](int d) { proc_.rotateValueDial(d); };
    addAndMakeVisible(*valueDial_);

    volumeKnob_ = std::make_unique<VolumePreviewKnob>(proc_.getApvts());
    volumeKnob_->onPreviewClick = [this] { proc_.pressPanelButton(PanelButton::Preview); };
    addAndMakeVisible(*volumeKnob_);

    auto makeBtn = [&](PanelButton id, const juce::String& txt, bool hasLed = true,
                       juce::Colour ledCol = juce::Colour(0xffff3626), bool accent = false)
    {
        auto btn = std::make_unique<HardwareButton>(txt, hasLed, ledCol, accent);
        btn->onClick = [this, id] { proc_.pressPanelButton(id); };
        addAndMakeVisible(*btn);
        hwButtons_[static_cast<size_t>(id)] = std::move(btn);
    };

    makeBtn(PanelButton::Power, "POWER", true, juce::Colour(0xff42e868), false);
    makeBtn(PanelButton::Preview, "PREVIEW", false, juce::Colour(0xffff3626), true);

    makeBtn(PanelButton::Perform, "PERFORM", true);
    makeBtn(PanelButton::Patch,   "PATCH",   true);
    makeBtn(PanelButton::GM,      "GM",      true);
    makeBtn(PanelButton::Rhythm,  "RHYTHM",  true);

    makeBtn(PanelButton::Utility, "UTILITY", true);
    makeBtn(PanelButton::System,  "SYSTEM",  true);
    makeBtn(PanelButton::Effects, "EFFECTS", true);
    makeBtn(PanelButton::Compare, "COMPARE", true, juce::Colour(0xffffb830));
    makeBtn(PanelButton::Info,    "INFO",    false);
    makeBtn(PanelButton::Palette, "PALETTE", true, juce::Colour(0xffffb830));

    makeBtn(PanelButton::EfxToggle,    "EFX",    true, juce::Colour(0xff42e868));
    makeBtn(PanelButton::ChorusToggle, "CHORUS", true, juce::Colour(0xff42e868));
    makeBtn(PanelButton::ReverbToggle, "REVERB", true, juce::Colour(0xff42e868));
    makeBtn(PanelButton::Write,        "WRITE",  false, juce::Colour(0xffff3626), true);

    makeBtn(PanelButton::Dec,         "DEC",   false);
    makeBtn(PanelButton::Inc,         "INC",   false);
    makeBtn(PanelButton::Shift,       "SHIFT", true, juce::Colour(0xffffb830));
    makeBtn(PanelButton::Exit,        "EXIT",  false);
    makeBtn(PanelButton::Enter,       "ENTER", false, juce::Colour(0xffff3626), true);
    makeBtn(PanelButton::CursorUp,    "^",     false);
    makeBtn(PanelButton::CursorDown,  "v",     false);
    makeBtn(PanelButton::CursorLeft,  "<",     false);
    makeBtn(PanelButton::CursorRight, ">",     false);

    makeBtn(PanelButton::ModeGroup,      "BANK/GRP", true);
    makeBtn(PanelButton::ModeToneSwitch, "TONE SW",  true);
    makeBtn(PanelButton::ModeToneSelect, "TONE SEL", true);
    makeBtn(PanelButton::ModeParameter,  "PARAM",    true, juce::Colour(0xffffb830), true);

    static constexpr const char* kTopLegends[16] = {
        "COMMON", "EFFECTS", "CONTROL", "WAVE", "LFO", "PITCH", "TVF", "TVA",
        "CHORUS", "REVERB", "KEY/VEL", "PART", "MIDI", "SYSTEM", "UTILITY", "WRITE"
    };
    static constexpr const char* kBotLegends[16] = {
        "USR/T1", "A/T2", "B/T3", "C/T4", "GM/S1", "XA/S2", "XB/S3", "XC/S4",
        "1", "2", "3", "4", "5", "6", "7", "8"
    };
    for (int i = 0; i < 16; ++i)
    {
        const auto id = static_cast<PanelButton>(static_cast<int>(PanelButton::Matrix1) + i);
        makeBtn(id, juce::String(i + 1), true, juce::Colour(0xffff3626));
        hwButtons_[static_cast<size_t>(id)]->setTopLegend(kTopLegends[i]);
        hwButtons_[static_cast<size_t>(id)]->setBottomLegend(kBotLegends[i]);
    }

    // Optional Drawers
    deepDrawer_ = std::make_unique<DeepEditorDrawer>(proc_);
    addChildComponent(*deepDrawer_);

    keysDrawer_ = std::make_unique<VirtualKeyboardStrip>();
    keysDrawer_->onNoteOn  = [this](int n, int v) { proc_.triggerVirtualNote(n, v); };
    keysDrawer_->onNoteOff = [this](int n) { proc_.releaseVirtualNote(n); };
    addChildComponent(*keysDrawer_);

    // Unified nSynth-style Overlay Preset Browser (added last so it renders on top)
    setupPresetBrowser();

    updateWindowDimensions();
    timerCallback();
    startTimerHz(30);
}

N1080AudioProcessorEditor::~N1080AudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File N1080AudioProcessorEditor::getUserPresetDir()
{
#if JUCE_MAC
    auto dir = juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                   .getChildFile("Library/Audio/Presets/nBundle Audio/n1080");
#else
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                   .getChildFile("nBundle Audio/n1080");
#endif
    dir.createDirectory();
    return dir;
}

void N1080AudioProcessorEditor::setupPresetBrowser()
{
    struct BankDef { BankGroup group; const char* code; const char* cat; };
    static constexpr BankDef kBanks[8] = {
        { BankGroup::PrA,  "PR-A",  "PR-A" },
        { BankGroup::PrB,  "PR-B",  "PR-B" },
        { BankGroup::PrC,  "PR-C",  "PR-C" },
        { BankGroup::GM,   "GM",    "GM" },
        { BankGroup::ExpA, "EXP-A", "EXP-A" },
        { BankGroup::ExpB, "EXP-B", "EXP-B" },
        { BankGroup::ExpC, "EXP-C", "EXP-C" },
        { BankGroup::ExpD, "EXP-D", "EXP-D" }
    };

    nbundle::PresetBrowser::Adapter adapter;
    adapter.pluginName = "n1080";
    adapter.filePatterns = "*.xml;*.syx";

    adapter.listPresets = []() -> std::vector<nbundle::PresetEntry>
    {
        std::vector<nbundle::PresetEntry> entries;
        const auto& fb = FactoryBank::instance();
        entries.reserve(700);

        for (int b = 0; b < 8; ++b)
        {
            const int count = fb.getBankSize(kBanks[b].group);
            for (int i = 0; i < count; ++i)
            {
                const auto& patch = fb.getPatch(kBanks[b].group, i);
                nbundle::PresetEntry e;
                e.key = "factory:" + juce::String(b) + ":" + juce::String(i);
                e.name = juce::String(i + 1).paddedLeft('0', 3) + "  " + juce::String(patch.name).trim();
                e.category = kBanks[b].cat;
                e.isUser = false;
                e.factoryIndex = (b << 8) | i;
                entries.push_back(std::move(e));
            }
        }

        // User presets (.xml and .syx)
        const auto userDir = getUserPresetDir();
        if (userDir.isDirectory())
        {
            juce::Array<juce::File> files;
            userDir.findChildFiles(files, juce::File::findFiles, false, "*.xml;*.syx");
            files.sort();
            for (const auto& f : files)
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
        if (currentUserPresetPath_.isNotEmpty())
            return "user:" + currentUserPresetPath_;

        const auto snap = proc_.getPanelSnapshot();
        int bIdx = 0;
        switch (snap.currentBank)
        {
            case BankGroup::PrA:  bIdx = 0; break;
            case BankGroup::PrB:  bIdx = 1; break;
            case BankGroup::PrC:  bIdx = 2; break;
            case BankGroup::GM:   bIdx = 3; break;
            case BankGroup::ExpA: bIdx = 4; break;
            case BankGroup::ExpB: bIdx = 5; break;
            case BankGroup::ExpC: bIdx = 6; break;
            case BankGroup::ExpD: bIdx = 7; break;
            case BankGroup::User:
            default:              return {};
        }
        return "factory:" + juce::String(bIdx) + ":" + juce::String(snap.patchNumber);
    };

    adapter.loadPreset = [this](const nbundle::PresetEntry& entry, juce::String& statusOut) -> bool
    {
        if (entry.isUser)
        {
            if (proc_.loadPresetFromFile(entry.file))
            {
                currentUserPresetPath_ = entry.file.getFullPathName();
                statusOut = "Loaded User Preset: " + entry.name;
                updatePresetDisplay();
                return true;
            }
            statusOut = "Failed to load preset: " + entry.name;
            return false;
        }

        const int bIdx = (entry.factoryIndex >> 8) & 0x07;
        const int pIdx = entry.factoryIndex & 0xFF;
        currentUserPresetPath_.clear();
        proc_.selectMode(PlayMode::Patch);
        proc_.selectBankAndPatch(kBanks[bIdx].group, pIdx);
        statusOut = "Loaded " + juce::String(kBanks[bIdx].code) + " " + entry.name;
        updatePresetDisplay();
        return true;
    };

    adapter.onSaveAs = [this] { saveUserPresetDialog(); };

    adapter.onInit = [this] {
        currentUserPresetPath_.clear();
        proc_.initCurrentPatch();
        updatePresetDisplay();
    };

    adapter.importPreset = [this](const juce::File& srcFile, juce::String& statusOut) -> bool
    {
        if (!srcFile.existsAsFile())
        {
            statusOut = "File does not exist.";
            return false;
        }
        const auto userDir = getUserPresetDir();
        auto dest = userDir.getChildFile(srcFile.getFileName());
        if (dest != srcFile)
            srcFile.copyFileTo(dest);

        const auto targetFile = dest.existsAsFile() ? dest : srcFile;
        if (proc_.loadPresetFromFile(targetFile))
        {
            currentUserPresetPath_ = targetFile.getFullPathName();
            statusOut = "Imported: " + targetFile.getFileNameWithoutExtension();
            updatePresetDisplay();
            return true;
        }
        statusOut = "Could not import preset file.";
        return false;
    };

    adapter.getUserDirectory = [] { return getUserPresetDir(); };

    adapter.onPresetChanged = [this] {
        updatePresetDisplay();
        if (deepDrawer_->isVisible())
            deepDrawer_->refreshFromState(proc_.getPanelSnapshot(), proc_.getCurrentPatchCopy());
        repaint();
    };

    adapter.deletePreset = [this](const nbundle::PresetEntry& entry, juce::String& statusOut) -> bool
    {
        if (!entry.isUser || !entry.file.existsAsFile())
            return false;
        const bool ok = entry.file.moveToTrash();
        if (ok && currentUserPresetPath_ == entry.file.getFullPathName())
            currentUserPresetPath_.clear();
        statusOut = ok ? ("Deleted: " + entry.name) : "Could not delete file.";
        return ok;
    };

    adapter.renamePreset = [this](const nbundle::PresetEntry& entry, const juce::String& newName, juce::String& statusOut) -> bool
    {
        if (!entry.isUser || !entry.file.existsAsFile() || newName.isEmpty())
            return false;
        auto target = entry.file.getSiblingFile(newName + entry.file.getFileExtension());
        if (target.existsAsFile())
        {
            statusOut = "A preset with that name already exists.";
            return false;
        }
        const bool ok = entry.file.moveFileTo(target);
        if (ok)
        {
            if (currentUserPresetPath_ == entry.file.getFullPathName())
                currentUserPresetPath_ = target.getFullPathName();
            statusOut = "Renamed to " + newName;
        }
        else
        {
            statusOut = "Rename failed.";
        }
        return ok;
    };

    presetBrowser_ = std::make_unique<nbundle::PresetBrowser>(std::move(adapter));
    presetBrowser_->onClosed = [this] { grabKeyboardFocus(); };
    addChildComponent(*presetBrowser_);
}

void N1080AudioProcessorEditor::saveUserPresetDialog()
{
    const auto userDir = getUserPresetDir();
    auto curName = juce::String(proc_.getCurrentPatchCopy().name).trim();
    if (curName.isEmpty()) curName = "User Patch";
    curName = juce::File::createLegalFileName(curName);

    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Save n1080 User Preset",
        userDir.getChildFile(curName + ".xml"),
        "*.xml");
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& fc) {
            auto f = fc.getResult();
            if (f == juce::File{}) return;
            if (!f.hasFileExtension(".xml"))
                f = f.withFileExtension(".xml");
            if (proc_.savePresetToFile(f))
            {
                currentUserPresetPath_ = f.getFullPathName();
                if (presetBrowser_) presetBrowser_->refresh();
                updatePresetDisplay();
            }
        });
}

void N1080AudioProcessorEditor::openPresetBrowserOverlay()
{
    if (!presetBrowser_) return;
    presetBrowser_->setBounds(getLocalBounds());
    presetBrowser_->open();
    presetBrowser_->toFront(true);
}

void N1080AudioProcessorEditor::closePresetBrowserOverlay()
{
    if (presetBrowser_ && presetBrowser_->isOpen())
        presetBrowser_->close();
}

void N1080AudioProcessorEditor::stepPreset(int delta)
{
    if (lastSnap_.playMode == PlayMode::Perform || lastSnap_.playMode == PlayMode::Rhythm)
    {
        currentUserPresetPath_.clear();
        proc_.rotateValueDial(delta);
        updatePresetDisplay();
        return;
    }

    if (presetBrowser_)
    {
        presetBrowser_->step(delta);
        updatePresetDisplay();
    }
}

void N1080AudioProcessorEditor::updatePresetDisplay()
{
    const auto snap = proc_.getPanelSnapshot();
    const auto patch = proc_.getCurrentPatchCopy();

    if (currentUserPresetPath_.isNotEmpty())
    {
        const juce::File uf(currentUserPresetPath_);
        presetDisplay_.setContent("USER", uf.getFileNameWithoutExtension(),
                                  juce::String(patch.category).trim(), nbundle::theme::kEmerald);
        return;
    }

    if (snap.playMode == PlayMode::Perform)
    {
        const auto& pf = FactoryBank::instance().getPerformance(snap.patchNumber);
        presetDisplay_.setContent("PERF " + juce::String(snap.patchNumber + 1).paddedLeft('0', 2),
                                  juce::String(pf.name).trim(), "16-PART", nbundle::theme::kSky);
        return;
    }
    if (snap.playMode == PlayMode::Rhythm)
    {
        const auto& rs = FactoryBank::instance().getRhythmSet(snap.patchNumber);
        presetDisplay_.setContent("RHY " + juce::String(snap.patchNumber + 1).paddedLeft('0', 2),
                                  juce::String(rs.name).trim(), "DRUMS", nbundle::theme::kCoral);
        return;
    }

    const juce::String tag = juce::String(getBankGroupName(snap.currentBank)).trim()
                           + " " + juce::String(snap.patchNumber + 1).paddedLeft('0', 3);
    const juce::String pName = juce::String(patch.name).trim();
    const juce::String cat = juce::String(patch.category).trim();
    const juce::Colour accent = (snap.currentBank == BankGroup::User) ? nbundle::theme::kEmerald : nbundle::theme::kGold;
    presetDisplay_.setContent(tag, pName.isEmpty() ? "Init Patch" : pName, cat, accent);
}

void N1080AudioProcessorEditor::setDrawerStates(bool deepOpen, bool keysOpen)
{
    proc_.showDeepEditor.store(deepOpen);
    proc_.showKeyboard.store(keysOpen);
    deepEditBtn_.setToggleState(deepOpen, juce::dontSendNotification);
    keysBtn_.setToggleState(keysOpen, juce::dontSendNotification);
    updateWindowDimensions();
    timerCallback();
}

void N1080AudioProcessorEditor::updateWindowDimensions()
{
    const bool deep = proc_.showDeepEditor.load();
    const bool keys = proc_.showKeyboard.load();
    deepDrawer_->setVisible(deep);
    keysDrawer_->setVisible(keys);
    const int totalH = kTopBarH + kRackH + (deep ? kDeepH : 0) + (keys ? kKeysH : 0);
    setSize(kBaseW, totalH);
    resized();
}

void N1080AudioProcessorEditor::timerCallback()
{
    auto snap = proc_.getPanelSnapshot();
    if (proc_.consumeMidiLed())
        midiLedHold_ = 6;
    else if (midiLedHold_ > 0)
        --midiLedHold_;
    snap.midiLed = (midiLedHold_ > 0);

    const float pL = proc_.getOutputPeakL();
    const float pR = proc_.getOutputPeakR();
    meterL_ = pL > meterL_ ? pL : meterL_ * 0.86f;
    meterR_ = pR > meterR_ ? pR : meterR_ * 0.86f;

    // Clear user-file marker if the user switched bank/patch via hardware panel buttons
    if (snap.currentBank != lastSnap_.currentBank || snap.patchNumber != lastSnap_.patchNumber
        || snap.playMode != lastSnap_.playMode)
    {
        if (snap.currentBank != BankGroup::User)
            currentUserPresetPath_.clear();
    }

    lastSnap_ = snap;
    lcd_->setSnapshot(snap);

    auto setLed = [&](PanelButton b, bool on) {
        if (auto& ptr = hwButtons_[static_cast<size_t>(b)])
            ptr->setLedState(snap.powered && on);
    };

    setLed(PanelButton::Power, snap.powered);
    setLed(PanelButton::Perform, snap.playMode == PlayMode::Perform);
    setLed(PanelButton::Patch,   snap.playMode == PlayMode::Patch);
    setLed(PanelButton::GM,      snap.playMode == PlayMode::GM);
    setLed(PanelButton::Rhythm,  snap.playMode == PlayMode::Rhythm);

    setLed(PanelButton::Utility, snap.editPage == EditPage::Utility);
    setLed(PanelButton::System,  snap.editPage == EditPage::System);
    setLed(PanelButton::Effects, snap.editPage == EditPage::Effects || snap.editPage == EditPage::Chorus || snap.editPage == EditPage::Reverb);
    setLed(PanelButton::Compare, snap.compareOn);
    setLed(PanelButton::Palette, snap.paletteOn);
    setLed(PanelButton::Shift,   snap.shiftOn);

    setLed(PanelButton::EfxToggle,    snap.efxOn);
    setLed(PanelButton::ChorusToggle, snap.chorusOn);
    setLed(PanelButton::ReverbToggle, snap.reverbOn);

    setLed(PanelButton::ModeGroup,      snap.matrixMode == MatrixMode::GroupSelect);
    setLed(PanelButton::ModeToneSwitch, snap.matrixMode == MatrixMode::ToneSwitch);
    setLed(PanelButton::ModeToneSelect, snap.matrixMode == MatrixMode::ToneSelect);
    setLed(PanelButton::ModeParameter,  snap.matrixMode == MatrixMode::Parameter);

    const bool paramMode = (snap.matrixMode == MatrixMode::Parameter);
    for (int i = 0; i < 16; ++i)
    {
        const auto id = static_cast<PanelButton>(static_cast<int>(PanelButton::Matrix1) + i);
        if (auto& ptr = hwButtons_[static_cast<size_t>(id)])
        {
            ptr->setLedState(snap.powered && snap.matrixLeds[static_cast<size_t>(i)]);
            ptr->setLegendHighlight(paramMode, !paramMode);
        }
    }

    abBtn_.setButtonText(proc_.isSlotB() ? "SLOT B" : "SLOT A");
    const bool xpOn = proc_.getSystemCopy().vintageDac;
    chipBtn_.setToggleState(xpOn, juce::dontSendNotification);
    chipBtn_.setButtonText(xpOn ? "XP-32k" : "HI-RES");

    updatePresetDisplay();

    if (deepDrawer_->isVisible())
        deepDrawer_->refreshFromState(snap, proc_.getCurrentPatchCopy());

    repaint(0, 0, getWidth(), kTopBarH + 46);
}

bool N1080AudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (presetBrowser_ && presetBrowser_->isOpen())
    {
        if (key == juce::KeyPress::escapeKey) { closePresetBrowserOverlay(); return true; }
        return false;
    }
    if (key == juce::KeyPress::leftKey)   { proc_.pressPanelButton(PanelButton::CursorLeft);  return true; }
    if (key == juce::KeyPress::rightKey)  { proc_.pressPanelButton(PanelButton::CursorRight); return true; }
    if (key == juce::KeyPress::upKey)     { proc_.rotateValueDial(+1); return true; }
    if (key == juce::KeyPress::downKey)   { proc_.rotateValueDial(-1); return true; }
    if (key == juce::KeyPress::returnKey) { proc_.pressPanelButton(PanelButton::Enter); return true; }
    if (key == juce::KeyPress::escapeKey) { proc_.pressPanelButton(PanelButton::Exit);  return true; }
    if (key == juce::KeyPress::spaceKey)  { proc_.pressPanelButton(PanelButton::Preview); return true; }
    return false;
}

void N1080AudioProcessorEditor::mouseDown(const juce::MouseEvent& e)
{
    if (dataCardRect_.contains(e.getPosition()))
        openDataCardMenu();
    else if (pcmCardRect_.contains(e.getPosition()))
        openPcmCardMenu();
    else if (phonesJackRect_.contains(e.getPosition()))
        proc_.pressPanelButton(PanelButton::Preview);
}

void N1080AudioProcessorEditor::launchLoadSampleDialog(int slot, bool folderMode)
{
    const int flags = folderMode
        ? (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories)
        : (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles);
    fileChooser_ = std::make_unique<juce::FileChooser>(
        folderMode ? "Select Multi-Sample WAV Folder" : "Load Hardware ROM (.rom/.bin), SoundFont (.sf2) or Sample (.wav/.aiff/.flac)",
        juce::File::getSpecialLocation(juce::File::userHomeDirectory),
        folderMode ? "*" : "*.rom;*.bin;*.sf2;*.wav;*.aif;*.aiff;*.flac");
    fileChooser_->launchAsync(flags, [this, slot](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (f.exists())
        {
            std::string msg;
            proc_.loadSampleBankFile(slot, f, msg);
            repaint();
        }
    });
}

void N1080AudioProcessorEditor::launchImportSysexDialog()
{
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Import JV-1080 SysEx Patch or Bank (.syx)",
        juce::File::getSpecialLocation(juce::File::userHomeDirectory),
        "*.syx;*.mid");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc) {
            const auto f = fc.getResult();
            if (f.existsAsFile())
            {
                std::string msg;
                proc_.importSysexFile(f, msg);
                repaint();
            }
        });
}

void N1080AudioProcessorEditor::launchExportSysexDialog()
{
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Export Current Patch as JV-1080 SysEx (.syx)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("n1080_patch.syx"),
        "*.syx");
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& fc) {
            const auto f = fc.getResult();
            if (f != juce::File{})
                proc_.exportCurrentPatchSysex(f);
        });
}

void N1080AudioProcessorEditor::openDataCardMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader("DATA CARD / SYSEX");
    m.addItem(1, "Import JV-1080 .SYX Patch / Bank...");
    m.addItem(2, "Export Current Patch as .SYX...");
    m.addSeparator();
    m.addItem(3, "Switch to USER Bank (001-128)");
    m.showMenuAsync(juce::PopupMenu::Options(), [this](int r) {
        if (r == 1) launchImportSysexDialog();
        else if (r == 2) launchExportSysexDialog();
        else if (r == 3) proc_.pressPanelButton(PanelButton::CardData);
    });
}

void N1080AudioProcessorEditor::openPcmCardMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader("PCM CARD & 4x EXPANSION (ROM / SF2 / WAV)");
    static constexpr const char* kSlotLbl[5] = { "PCM Card", "EXP-A", "EXP-B", "EXP-C", "EXP-D" };
    for (int s = 0; s < 5; ++s)
    {
        const auto cur = proc_.getSampleSlotLabel(s);
        const juce::String suffix = cur.empty() ? " [INT ROM]" : (" [" + juce::String(cur) + "]");
        m.addItem(10 + s, "Load .ROM/.BIN / .SF2 / .WAV into " + juce::String(kSlotLbl[s]) + suffix + "...");
    }
    m.addItem(20, "Load Folder Multi-Sample into PCM Card...");
    m.addSeparator();
    m.addItem(30, "Clear PCM Card Slot (Restore INT ROM)");
    m.addItem(31, "Cycle Factory Expansion Banks (XP-A..D)");
    m.showMenuAsync(juce::PopupMenu::Options(), [this](int r) {
        if (r >= 10 && r <= 14) launchLoadSampleDialog(r - 10, false);
        else if (r == 20) launchLoadSampleDialog(0, true);
        else if (r == 30) proc_.clearSampleBankSlot(0);
        else if (r == 31) proc_.pressPanelButton(PanelButton::CardPcm);
    });
}

void N1080AudioProcessorEditor::openImportExportMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader("HARDWARE ROM / SOUNDFONT / SYSEX");
    m.addItem(1, "Load Hardware ROM (.rom/.bin) / .SF2 / .WAV -> PCM Card...");
    m.addItem(2, "Load Folder Multi-Sample -> PCM Card...");
    m.addSeparator();
    m.addItem(3, "Import JV-1080 .SYX Patch / Bank...");
    m.addItem(4, "Export Current Patch as .SYX...");
    m.addSeparator();
    m.addItem(5, "Clear PCM Card Slot");
    m.showMenuAsync(juce::PopupMenu::Options(), [this](int r) {
        if (r == 1) launchLoadSampleDialog(0, false);
        else if (r == 2) launchLoadSampleDialog(0, true);
        else if (r == 3) launchImportSysexDialog();
        else if (r == 4) launchExportSysexDialog();
        else if (r == 5) proc_.clearSampleBankSlot(0);
    });
}

void N1080AudioProcessorEditor::paintTopBar(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour(nbundle::theme::kBgHeader);
    g.fillRect(area);
    g.setColour(nbundle::theme::kCardBorder);
    g.drawHorizontalLine(area.getBottom() - 1, 0.0f, static_cast<float>(area.getWidth()));

    g.setColour(nbundle::theme::kGold);
    g.setFont(N1080LookAndFeel::uiFont(13.0f, true));
    g.drawText("n1080", 10, 0, 52, area.getHeight(), juce::Justification::centredLeft);

    g.setColour(nbundle::theme::kTextDim);
    g.setFont(N1080LookAndFeel::uiFont(9.5f, true));
    g.drawText("V:" + juce::String(lastSnap_.activeVoices).paddedLeft('0', 2) + "/64",
               64, 0, 62, area.getHeight(), juce::Justification::centredLeft);

    auto mRect = juce::Rectangle<float>(774.0f, 11.0f, 116.0f, 16.0f);
    g.setColour(juce::Colour(0xff090b0f));
    g.fillRoundedRectangle(mRect, 3.0f);
    g.setColour(juce::Colour(0xff262c36));
    g.drawRoundedRectangle(mRect, 3.0f, 0.8f);
    auto drawBar = [&](float y, float lvl) {
        const float w = std::clamp(lvl, 0.0f, 1.0f) * (mRect.getWidth() - 4.0f);
        g.setColour(lvl > 0.92f ? nbundle::theme::kRedAlert : (lvl > 0.72f ? nbundle::theme::kGold : nbundle::theme::kEmerald));
        g.fillRoundedRectangle(mRect.getX() + 2.0f, y, w, 4.5f, 1.5f);
    };
    drawBar(mRect.getY() + 2.8f, meterL_);
    drawBar(mRect.getY() + 8.7f, meterR_);
}

void N1080AudioProcessorEditor::paintPhonesJack(juce::Graphics& g, juce::Rectangle<float> area)
{
    const float sz = std::min(area.getWidth(), area.getHeight());
    auto c = juce::Rectangle<float>(area.getCentreX() - sz * 0.5f, area.getCentreY() - sz * 0.5f, sz, sz);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff78808f), c.getX(), c.getY(),
                                           juce::Colour(0xff2c3038), c.getRight(), c.getBottom(), false));
    g.fillEllipse(c);
    g.setColour(juce::Colour(0xffb4bccb));
    g.drawEllipse(c.reduced(2.5f), 1.6f);
    g.setColour(juce::Colour(0xff060709));
    g.fillEllipse(c.reduced(6.5f));
}

void N1080AudioProcessorEditor::paintCardSlot(juce::Graphics& g, juce::Rectangle<float> area,
                                              const juce::String& title, const juce::String& sub)
{
    g.setColour(juce::Colour(0xff0c0d10));
    g.fillRoundedRectangle(area, 3.0f);
    g.setColour(juce::Colour(0xff343943));
    g.drawRoundedRectangle(area, 3.0f, 1.0f);

    auto slit = area.reduced(8.0f, 0.0f).withTrimmedTop(14.0f).withHeight(7.0f).withTrimmedRight(22.0f);
    g.setColour(juce::Colour(0xff040507));
    g.fillRect(slit);
    g.setColour(juce::Colour(0xff2a2e36));
    g.drawHorizontalLine(static_cast<int>(slit.getBottom()), slit.getX(), slit.getRight());

    auto eject = juce::Rectangle<float>(area.getRight() - 20.0f, slit.getY() - 2.0f, 12.0f, 11.0f);
    g.setColour(juce::Colour(0xff424752));
    g.fillRoundedRectangle(eject, 1.5f);
    g.setColour(juce::Colour(0xff1e2128));
    g.drawRoundedRectangle(eject, 1.5f, 1.0f);

    g.setColour(juce::Colour(0xffbfc7d4));
    g.setFont(N1080LookAndFeel::uiFont(8.5f, true));
    g.drawText(title, area.getX() + 8.0f, area.getY() + 2.0f, 70.0f, 11.0f, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xff7d8594));
    g.setFont(N1080LookAndFeel::uiFont(7.8f, true));
    g.drawText(sub, area.getX() + 54.0f, area.getY() + 2.0f, area.getWidth() - 62.0f, 11.0f, juce::Justification::centredRight);
}

void N1080AudioProcessorEditor::paintRackFaceplate(juce::Graphics& g, juce::Rectangle<int> rack)
{
    auto rf = rack.toFloat();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff22252b), rf.getX(), rf.getY(),
                                           juce::Colour(0xff15171b), rf.getX(), rf.getBottom(), false));
    g.fillRect(rf);

    g.setColour(juce::Colours::white.withAlpha(0.018f));
    for (int y = rack.getY() + 2; y < rack.getBottom(); y += 3)
        g.drawHorizontalLine(y, rf.getX() + 28.0f, rf.getRight() - 28.0f);

    g.setColour(juce::Colour(0xff3c424e));
    g.drawHorizontalLine(rack.getY(), rf.getX(), rf.getRight());
    g.setColour(juce::Colours::black);
    g.drawHorizontalLine(rack.getBottom() - 1, rf.getX(), rf.getRight());

    drawRackEarStrip(g, rf.withWidth(28.0f), true);
    drawRackEarStrip(g, rf.withLeft(rf.getRight() - 28.0f), false);

    const float x0 = rf.getX() + 36.0f;
    const float y0 = rf.getY();

    g.setColour(juce::Colour(0xffe6eaf0));
    g.setFont(N1080LookAndFeel::uiFont(19.0f, true));
    g.drawText("n1080", static_cast<int>(x0), static_cast<int>(y0 + 9), 76, 22, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xffd49e44));
    g.setFont(N1080LookAndFeel::uiFont(9.0f, true));
    g.drawText("64 VOICE SYNTHESIZER MODULE", static_cast<int>(x0 + 72), static_cast<int>(y0 + 11), 180, 11, juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff8e96a6));
    g.setFont(N1080LookAndFeel::uiFont(8.0f, false));
    g.drawText("4x EXPANSION  /  10 STRUCTURES  /  40 EFX", static_cast<int>(x0 + 72), static_cast<int>(y0 + 23), 240, 11, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xff353b46));
    g.drawHorizontalLine(static_cast<int>(y0 + 39), x0, rf.getRight() - 36.0f);

    auto drawSectionTitle = [&](float x, float y, float w, const juce::String& txt, juce::Colour col = juce::Colour(0xffadb6c4))
    {
        g.setColour(col);
        g.setFont(N1080LookAndFeel::uiFont(8.2f, true));
        g.drawFittedText(txt, static_cast<int>(x), static_cast<int>(y), static_cast<int>(w), 11, juce::Justification::centred, 1, 0.85f);
        g.setColour(col.withAlpha(0.35f));
        const float midY = y + 5.5f;
        const float tw = std::min(w - 8.0f, static_cast<float>(txt.length()) * 5.6f + 8.0f);
        const float cx = x + w * 0.5f;
        if (cx - tw * 0.5f > x + 2.0f) g.drawLine(x, midY, cx - tw * 0.5f, midY, 0.9f);
        if (cx + tw * 0.5f < x + w - 2.0f) g.drawLine(cx + tw * 0.5f, midY, x + w, midY, 0.9f);
    };

    g.setColour(juce::Colour(0xffadb6c4));
    g.setFont(N1080LookAndFeel::uiFont(8.0f, true));
    g.drawText("PHONES", phonesJackRect_.getX() - 6, phonesJackRect_.getY() - 13, phonesJackRect_.getWidth() + 12, 12, juce::Justification::centred);
    paintPhonesJack(g, phonesJackRect_.toFloat());

    auto volB = volumeKnob_->getBounds();
    g.setColour(juce::Colour(0xffadb6c4));
    g.setFont(N1080LookAndFeel::uiFont(8.0f, true));
    g.drawText("VOLUME", volB.getX() - 6, volB.getY() - 13, volB.getWidth() + 12, 12, juce::Justification::centred);
    g.setColour(juce::Colour(0xffd49e44));
    g.setFont(N1080LookAndFeel::uiFont(7.4f, true));
    g.drawText("PUSH: PREVIEW", volB.getX() - 12, volB.getBottom() + 1, volB.getWidth() + 24, 11, juce::Justification::centred);

    const auto pcmName = proc_.getSampleSlotLabel(0);
    paintCardSlot(g, dataCardRect_.toFloat(), "DATA", "SYX / USER");
    paintCardSlot(g, pcmCardRect_.toFloat(),  "PCM",  pcmName.empty() ? "ROM/SF2/EXP" : juce::String(pcmName).substring(0, 12));

    const float midiX = static_cast<float>(lcd_->getX()) + 4.0f;
    const float midiY = y0 + 45.0f;
    const bool midiLit = lastSnap_.powered && lastSnap_.midiLed;
    if (midiLit)
    {
        g.setColour(juce::Colour(0xff42ff70).withAlpha(0.35f));
        g.fillEllipse(midiX - 3.0f, midiY - 3.0f, 13.0f, 13.0f);
    }
    g.setColour(midiLit ? juce::Colour(0xff42ff70) : juce::Colour(0xff1b3320));
    g.fillEllipse(midiX, midiY, 7.0f, 7.0f);
    g.setColour(juce::Colour(0xff9aa3b2));
    g.setFont(N1080LookAndFeel::uiFont(7.8f, true));
    g.drawText("MIDI MESSAGE", static_cast<int>(midiX + 11), static_cast<int>(midiY - 2), 90, 11, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xff8e96a6));
    g.setFont(N1080LookAndFeel::uiFont(7.8f, true));
    g.drawText("40x2 DOT MATRIX LCD", lcd_->getRight() - 130, static_cast<int>(midiY - 2), 130, 11, juce::Justification::centredRight);

    drawSectionTitle(198.0f, y0 + 148.0f, 186.0f, "MODE");
    drawSectionTitle(392.0f, y0 + 148.0f, 124.0f, "EFFECTS SW", juce::Colour(0xff67c98d));
    drawSectionTitle(198.0f, y0 + 214.0f, 318.0f, "SYSTEM / UTILITY / EDIT");

    drawSectionTitle(532.0f, y0 + 45.0f, 124.0f, "VALUE");
    drawSectionTitle(532.0f, y0 + 174.0f, 124.0f, "CURSOR / DATA");
    g.setColour(juce::Colour(0xffd49e44));
    g.setFont(N1080LookAndFeel::uiFont(7.0f, true));
    auto entB = hwButtons_[static_cast<size_t>(PanelButton::Enter)]->getBounds();
    g.drawText("ROM PLAY", entB.getX() - 4, entB.getY() - 11, entB.getWidth() + 8, 10, juce::Justification::centred);

    drawSectionTitle(670.0f, y0 + 45.0f, 274.0f, "PARAMETER  /  TONE-PART  /  BANK-NUMBER",
                     lastSnap_.matrixMode == MatrixMode::Parameter ? juce::Colour(0xfff2b24c) : juce::Colour(0xffc9d2e0));

    g.setColour(juce::Colour(0xff2c313b));
    g.drawVerticalLine(190, y0 + 44.0f, rf.getBottom() - 12.0f);
    g.drawVerticalLine(524, y0 + 44.0f, rf.getBottom() - 12.0f);
    g.drawVerticalLine(663, y0 + 44.0f, rf.getBottom() - 12.0f);
}

void N1080AudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(nbundle::theme::kBgObsidian);
    paintTopBar(g, { 0, 0, kBaseW, kTopBarH });
    paintRackFaceplate(g, { 0, kTopBarH, kBaseW, kRackH });
}

void N1080AudioProcessorEditor::resized()
{
    // ---- Top Utility Strip (980 x 38) ----
    prevPresetBtn_.setBounds(132, 6, 24, 26);
    presetDisplay_.setBounds(158, 6, 268, 26);
    nextPresetBtn_.setBounds(428, 6, 24, 26);

    abBtn_.setBounds(462, 7, 52, 24);
    chipBtn_.setBounds(518, 7, 54, 24);
    importBtn_.setBounds(576, 7, 64, 24);
    deepEditBtn_.setBounds(644, 7, 72, 24);
    keysBtn_.setBounds(720, 7, 46, 24);
    scaleBox_.setBounds(898, 7, 72, 24);

    // ---- 2U Hardware Rack Faceplate (980 x 314) ----
    const int ry = kTopBarH;

    // Zone 1: Power, Phones, Volume, Data/PCM Cards
    hwButtons_[static_cast<size_t>(PanelButton::Power)]->setBounds(38, ry + 62, 48, 32);
    phonesJackRect_ = { 46, ry + 122, 32, 32 };
    volumeKnob_->setBounds(112, ry + 64, 66, 66);
    hwButtons_[static_cast<size_t>(PanelButton::Preview)]->setBounds(112, ry + 148, 66, 22);

    dataCardRect_ = { 38, ry + 190, 144, 40 };
    pcmCardRect_  = { 38, ry + 240, 144, 40 };

    // Zone 2: 40x2 LCD + Mode / Effects SW / System-Edit
    lcd_->setBounds(198, ry + 58, 318, 80);

    const int modeY = ry + 163;
    hwButtons_[static_cast<size_t>(PanelButton::Perform)]->setBounds(198, modeY, 45, 34);
    hwButtons_[static_cast<size_t>(PanelButton::Patch)]->setBounds(245, modeY, 45, 34);
    hwButtons_[static_cast<size_t>(PanelButton::GM)]->setBounds(292, modeY, 45, 34);
    hwButtons_[static_cast<size_t>(PanelButton::Rhythm)]->setBounds(339, modeY, 45, 34);

    hwButtons_[static_cast<size_t>(PanelButton::EfxToggle)]->setBounds(392, modeY, 40, 34);
    hwButtons_[static_cast<size_t>(PanelButton::ChorusToggle)]->setBounds(434, modeY, 40, 34);
    hwButtons_[static_cast<size_t>(PanelButton::ReverbToggle)]->setBounds(476, modeY, 40, 34);

    const int sysY = ry + 229;
    hwButtons_[static_cast<size_t>(PanelButton::Utility)]->setBounds(198, sysY, 44, 34);
    hwButtons_[static_cast<size_t>(PanelButton::System)]->setBounds(244, sysY, 44, 34);
    hwButtons_[static_cast<size_t>(PanelButton::Effects)]->setBounds(290, sysY, 44, 34);
    hwButtons_[static_cast<size_t>(PanelButton::Compare)]->setBounds(336, sysY, 46, 34);
    hwButtons_[static_cast<size_t>(PanelButton::Info)]->setBounds(384, sysY, 40, 34);
    hwButtons_[static_cast<size_t>(PanelButton::Palette)]->setBounds(426, sysY, 46, 34);
    hwButtons_[static_cast<size_t>(PanelButton::Write)]->setBounds(474, sysY, 42, 34);

    // Zone 3: VALUE Dial + DEC/INC + SHIFT/EXIT/ENTER + Cursors
    valueDial_->setBounds(556, ry + 60, 76, 76);
    hwButtons_[static_cast<size_t>(PanelButton::Dec)]->setBounds(536, ry + 142, 56, 23);
    hwButtons_[static_cast<size_t>(PanelButton::Inc)]->setBounds(596, ry + 142, 56, 23);

    hwButtons_[static_cast<size_t>(PanelButton::Shift)]->setBounds(532, ry + 190, 44, 27);
    hwButtons_[static_cast<size_t>(PanelButton::Exit)]->setBounds(532, ry + 223, 44, 25);
    hwButtons_[static_cast<size_t>(PanelButton::Enter)]->setBounds(532, ry + 262, 44, 27);

    hwButtons_[static_cast<size_t>(PanelButton::CursorUp)]->setBounds(606, ry + 198, 24, 23);
    hwButtons_[static_cast<size_t>(PanelButton::CursorLeft)]->setBounds(582, ry + 223, 24, 23);
    hwButtons_[static_cast<size_t>(PanelButton::CursorRight)]->setBounds(630, ry + 223, 24, 23);
    hwButtons_[static_cast<size_t>(PanelButton::CursorDown)]->setBounds(606, ry + 248, 24, 23);

    // Zone 4: Context Modes + 2x8 Matrix
    const int ctxX = 670;
    hwButtons_[static_cast<size_t>(PanelButton::ModeGroup)]->setBounds(ctxX, ry + 68, 50, 36);
    hwButtons_[static_cast<size_t>(PanelButton::ModeToneSwitch)]->setBounds(ctxX, ry + 112, 50, 36);
    hwButtons_[static_cast<size_t>(PanelButton::ModeToneSelect)]->setBounds(ctxX, ry + 156, 50, 36);
    hwButtons_[static_cast<size_t>(PanelButton::ModeParameter)]->setBounds(ctxX, ry + 200, 50, 36);

    const int matX = 722;
    const int colW = 28;
    const int row1Y = ry + 68;
    const int row2Y = ry + 168;
    for (int i = 0; i < 8; ++i)
    {
        const auto idTop = static_cast<PanelButton>(static_cast<int>(PanelButton::Matrix1) + i);
        const auto idBot = static_cast<PanelButton>(static_cast<int>(PanelButton::Matrix9) + i);
        hwButtons_[static_cast<size_t>(idTop)]->setBounds(matX + i * colW, row1Y, colW - 1, 66);
        hwButtons_[static_cast<size_t>(idBot)]->setBounds(matX + i * colW, row2Y, colW - 1, 66);
    }

    int yNext = kTopBarH + kRackH;
    if (deepDrawer_->isVisible())
    {
        deepDrawer_->setBounds(0, yNext, kBaseW, kDeepH);
        yNext += kDeepH;
    }
    if (keysDrawer_->isVisible())
    {
        keysDrawer_->setBounds(0, yNext, kBaseW, kKeysH);
    }

    if (presetBrowser_)
        presetBrowser_->setBounds(getLocalBounds());
}

} // namespace n1080

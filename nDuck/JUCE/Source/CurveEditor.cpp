#include "CurveEditor.h"

#include <cmath>
#include "Theme.h"

namespace
{
constexpr float kPointRadius = 5.0f;
constexpr float kHitRadius = 9.0f;
constexpr float kLabelGutter = 34.0f;
constexpr size_t kMaxUndo = 100;
constexpr float kTensionPixelsPerUnit = 120.0f;

juce::String formatGain(float y)
{
    if (y <= 0.0005f)
        return juce::String::fromUTF8("-\xe2\x88\x9e dB");

    return juce::String(20.0f * std::log10(y), 1) + " dB";
}

juce::String formatPosition(float x, int grid)
{
    if (grid > 0)
    {
        const float steps = x * static_cast<float>(grid);
        if (std::abs(steps - std::round(steps)) < 1.0e-3f)
        {
            int num = juce::roundToInt(steps);
            int den = grid;
            while (num > 0 && num % 2 == 0 && den % 2 == 0)
            {
                num /= 2;
                den /= 2;
            }
            return num == 0 ? juce::String("0") : (num == den ? juce::String("1") : juce::String(num) + "/" + juce::String(den));
        }
    }

    return juce::String(x * 100.0f, 1) + " %";
}
} // namespace

CurveEditor::CurveEditor()
{
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
}

void CurveEditor::setCurve(const NDuck::DuckCurve& newCurve)
{
    if (newCurve == curve)
        return;

    curve = newCurve;
    dragIndex = -1;
    tensionSegment = -1;
    repaint();
}

void CurveEditor::setGridDivisions(int divisions)
{
    if (divisions == gridDivisions)
        return;

    gridDivisions = divisions;
    repaint();
}

void CurveEditor::setGridY(int divisions)
{
    if (divisions != gridY)
    {
        gridY = juce::jmax(1, divisions);
        repaint();
    }
}

void CurveEditor::setSnapEnabled(bool enabled)
{
    if (enabled != snapEnabled)
    {
        snapEnabled = enabled;
        repaint();
    }
}

void CurveEditor::setDepth(float newDepth)
{
    if (std::abs(newDepth - depth) < 1.0e-4f)
        return;

    depth = newDepth;
    repaint();
}

void CurveEditor::setPlayhead(float phase, float duckGain, bool visible)
{
    if (phase == playPhase && duckGain == playGain && visible == playVisible)
        return;

    playPhase = phase;
    playGain = duckGain;
    playVisible = visible;
    repaint();
}

//==============================================================================
juce::Rectangle<float> CurveEditor::getPlotArea() const
{
    return getLocalBounds().toFloat().withTrimmedLeft(kLabelGutter).reduced(8.0f, 10.0f);
}

juce::Point<float> CurveEditor::toScreen(float x, float y) const
{
    const auto plot = getPlotArea();
    return { plot.getX() + x * plot.getWidth(), plot.getBottom() - y * plot.getHeight() };
}

juce::Point<float> CurveEditor::fromScreen(juce::Point<float> position) const
{
    const auto plot = getPlotArea();
    return { juce::jlimit(0.0f, 1.0f, (position.x - plot.getX()) / plot.getWidth()),
             juce::jlimit(0.0f, 1.0f, (plot.getBottom() - position.y) / plot.getHeight()) };
}

int CurveEditor::hitTestPoint(juce::Point<float> position) const
{
    int best = -1;
    float bestDistance = kHitRadius;
    const auto& points = curve.getPoints();

    // Iterate backwards so that the later point of a vertical step wins on equal distance.
    for (int i = static_cast<int>(points.size()) - 1; i >= 0; --i)
    {
        const float distance = toScreen(points[static_cast<size_t>(i)].x, points[static_cast<size_t>(i)].y).getDistanceFrom(position);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = i;
        }
    }

    return best;
}

bool CurveEditor::getTensionHandlePos(int segmentIndex, juce::Point<float>& screenPos) const
{
    const auto& points = curve.getPoints();
    if (!juce::isPositiveAndBelow(segmentIndex, static_cast<int>(points.size()) - 1))
        return false;

    const auto& a = points[static_cast<size_t>(segmentIndex)];
    const auto& b = points[static_cast<size_t>(segmentIndex + 1)];
    if (b.x - a.x <= 1.0e-4f || std::abs(b.y - a.y) < 1.0e-4f)
        return false;

    const auto sa = toScreen(a.x, a.y);
    const auto sb = toScreen(b.x, b.y);
    if (std::abs(sb.x - sa.x) < 18.0f)
        return false;

    const float midX = 0.5f * (a.x + b.x);
    const float midY = a.y + (b.y - a.y) * NDuck::DuckCurve::shapeSegment(0.5f, a.tension);
    screenPos = toScreen(midX, midY);
    return true;
}

int CurveEditor::hitTestTensionHandle(juce::Point<float> position) const
{
    int best = -1;
    float bestDistance = kHitRadius;
    const int numSegments = curve.getNumPoints() - 1;

    for (int i = 0; i < numSegments; ++i)
    {
        juce::Point<float> handlePos;
        if (getTensionHandlePos(i, handlePos))
        {
            const float distance = handlePos.getDistanceFrom(position);
            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = i;
            }
        }
    }

    return best;
}

int CurveEditor::hitTestSegment(juce::Point<float> position) const
{
    const auto x = fromScreen(position).x;
    const int segment = curve.findSegment(x);
    const auto& points = curve.getPoints();

    if (points[static_cast<size_t>(segment + 1)].x - points[static_cast<size_t>(segment)].x <= 0.0f)
        return -1;

    if (std::abs(points[static_cast<size_t>(segment + 1)].y - points[static_cast<size_t>(segment)].y) < 1.0e-4f)
        return -1; // flat segment: bending has no effect

    return segment;
}

juce::Point<float> CurveEditor::applySnap(juce::Point<float> value, bool shiftHeld) const noexcept
{
    const bool active = snapEnabled != shiftHeld;
    if (active)
    {
        if (gridDivisions > 0)
            value.x = std::round(value.x * static_cast<float>(gridDivisions)) / static_cast<float>(gridDivisions);
        if (gridY > 0)
            value.y = std::round(value.y * static_cast<float>(gridY)) / static_cast<float>(gridY);
        return { juce::jlimit(0.0f, 1.0f, value.x), juce::jlimit(0.0f, 1.0f, value.y) };
    }

    return { value.x, magnetY(value.y) };
}

float CurveEditor::magnetY(float y) noexcept
{
    // Only a gentle magnet to full / no gain, so a point can sit exactly at 0 dB or -inf.
    if (y > 0.985f) return 1.0f;
    if (y < 0.015f) return 0.0f;
    return y;
}

void CurveEditor::pushUndo()
{
    undoStack.push_back(curve);
    if (undoStack.size() > kMaxUndo)
        undoStack.erase(undoStack.begin());
    redoStack.clear();
}

void CurveEditor::commitChange()
{
    repaint();

    if (onCurveChanged)
        onCurveChanged(curve);

    if (onHistoryChanged)
        onHistoryChanged();
}

//==============================================================================
void CurveEditor::applyShape(int shapeIndex)
{
    pushUndo();
    curve = NDuck::DuckCurve::fromShape(shapeIndex);
    commitChange();
}

void CurveEditor::invert()
{
    pushUndo();
    curve.invert();
    commitChange();
}

void CurveEditor::flip()
{
    pushUndo();
    curve.flipHorizontally();
    commitChange();
}

void CurveEditor::undo()
{
    if (undoStack.empty())
        return;

    redoStack.push_back(curve);
    curve = undoStack.back();
    undoStack.pop_back();
    commitChange();
}

void CurveEditor::redo()
{
    if (redoStack.empty())
        return;

    undoStack.push_back(curve);
    curve = redoStack.back();
    redoStack.pop_back();
    commitChange();
}

//==============================================================================
juce::Path CurveEditor::buildCurvePath(float depthAmount) const
{
    const auto plot = getPlotArea();
    // Sample at twice the pixel density so vertical steps stay sharp.
    const int steps = juce::jmax(128, juce::roundToInt(plot.getWidth() * 2.0f));
    juce::Path path;

    for (int i = 0; i <= steps; ++i)
    {
        const float x = static_cast<float>(i) / static_cast<float>(steps);
        const float value = 1.0f - depthAmount * (1.0f - curve.evaluate(x));
        const auto p = toScreen(x, value);

        if (i == 0)
            path.startNewSubPath(p);
        else
            path.lineTo(p);
    }

    return path;
}

void CurveEditor::resized()
{
    repaint();
}

void CurveEditor::paint(juce::Graphics& g)
{
    using namespace NDuck::theme;

    const auto bounds = getLocalBounds().toFloat();
    g.setColour(glass);
    g.fillRoundedRectangle(bounds, 4.0f);
    drawOutline(g, bounds, 4.0f);

    const auto plot = getPlotArea();

    // Grid: X divisions of the cycle, Y divisions of the gain.
    if (gridDivisions > 0)
    {
        const int major = juce::jmax(1, gridDivisions / 4);
        for (int i = 0; i <= gridDivisions; ++i)
        {
            const float x = toScreen(static_cast<float>(i) / static_cast<float>(gridDivisions), 0.0f).x;
            g.setColour(grid.withAlpha(i % major == 0 ? 0.45f : 0.18f));
            g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        }
    }

    for (int i = 0; i <= gridY; ++i)
    {
        const float y = toScreen(0.0f, static_cast<float>(i) / static_cast<float>(gridY)).y;
        g.setColour(grid.withAlpha(i == 0 || i == gridY ? 0.45f : 0.18f));
        g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
    }

    // dB labels in the gutter.
    struct GainLabel { float y; const char* label; };
    const GainLabel gainLabels[] { { 1.0f, "0" }, { 0.5f, "-6" }, { 0.25f, "-12" }, { 0.0f, "-inf" } };
    g.setFont(font(9.0f));
    for (const auto& label : gainLabels)
    {
        const float y = toScreen(0.0f, label.y).y;
        g.setColour(textDim.withAlpha(0.8f));
        g.drawText(label.label, juce::Rectangle<float>(2.0f, y - 6.0f, kLabelGutter - 6.0f, 12.0f), juce::Justification::centredRight);
    }

    if (paintBackground)
    {
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(plot.toNearestInt());
        paintBackground(g, plot);
    }

    // Effective curve (with depth) as a filled area: shows how much signal is removed.
    {
        auto effective = buildCurvePath(depth);
        juce::Path fill(effective);
        fill.lineTo(plot.getRight(), plot.getY());
        fill.lineTo(plot.getX(), plot.getY());
        fill.closeSubPath();

        g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.06f), 0.0f, plot.getY(),
                                               accent.withAlpha(0.28f), 0.0f, plot.getBottom(), false));
        g.fillPath(fill);

        if (depth < 0.999f)
        {
            juce::Path dashed;
            const float dashes[] { 4.0f, 4.0f };
            juce::PathStrokeType(1.2f).createDashedStroke(dashed, effective, dashes, 2);
            g.setColour(text.withAlpha(0.45f));
            g.fillPath(dashed);
        }
    }

    // Drawn curve.
    {
        const auto path = buildCurvePath(1.0f);
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.strokePath(path, juce::PathStrokeType(3.2f), juce::AffineTransform::translation(0.0f, 1.0f));
        g.setColour(accent);
        g.strokePath(path, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Playhead.
    if (playVisible)
    {
        const float x = toScreen(playPhase, 0.0f).x;
        g.setColour(text.withAlpha(0.35f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());

        const auto dot = toScreen(playPhase, playGain);
        g.setColour(text);
        g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre(dot));
    }

    // Midpoint tension handles (diamond markers on every curved/sloped segment).
    const auto& points = curve.getPoints();
    for (int i = 0; i < static_cast<int>(points.size()) - 1; ++i)
    {
        juce::Point<float> handlePos;
        if (!getTensionHandlePos(i, handlePos))
            continue;

        const bool active = (i == tensionSegment) || (dragIndex < 0 && tensionSegment < 0 && hoverIndex < 0 && i == hoverTensionSegment);
        const bool bent = std::abs(points[static_cast<size_t>(i)].tension) > 0.02f;
        const float r = active ? 5.0f : 3.8f;

        juce::Path diamond;
        diamond.startNewSubPath(handlePos.x, handlePos.y - r);
        diamond.lineTo(handlePos.x + r, handlePos.y);
        diamond.lineTo(handlePos.x, handlePos.y + r);
        diamond.lineTo(handlePos.x - r, handlePos.y);
        diamond.closeSubPath();

        g.setColour(glass.withAlpha(0.95f));
        g.fillPath(diamond);
        g.setColour(active ? accentBright : accent.withAlpha(bent ? 0.92f : 0.68f));
        g.strokePath(diamond, juce::PathStrokeType(active ? 1.8f : 1.3f));

        if (active || bent)
        {
            g.setColour(active ? accentBright : accent.withAlpha(0.85f));
            g.fillEllipse(juce::Rectangle<float>(2.8f, 2.8f).withCentre(handlePos));
        }
    }

    // Points.
    for (int i = 0; i < static_cast<int>(points.size()); ++i)
    {
        const auto& p = points[static_cast<size_t>(i)];
        const auto centre = toScreen(p.x, p.y);
        const bool active = i == dragIndex || (dragIndex < 0 && tensionSegment < 0 && i == hoverIndex);
        const float radius = active ? kPointRadius + 1.5f : kPointRadius;
        const auto area = juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre);

        g.setColour(glass);
        g.fillEllipse(area);
        g.setColour(active ? accentBright : accent);
        g.drawEllipse(area, 2.0f);
        if (active)
            g.fillEllipse(area.reduced(3.0f));
    }

    // Readout.
    juce::String readout;
    if (dragIndex >= 0)
        readout = formatPosition(points[static_cast<size_t>(dragIndex)].x, gridDivisions) + "  " + formatGain(points[static_cast<size_t>(dragIndex)].y);
    else if (tensionSegment >= 0)
        readout = "Bend " + juce::String(juce::roundToInt(points[static_cast<size_t>(tensionSegment)].tension * 100.0f)) + "%";
    else if (hoverIndex >= 0)
        readout = formatPosition(points[static_cast<size_t>(hoverIndex)].x, gridDivisions) + "  " + formatGain(points[static_cast<size_t>(hoverIndex)].y);
    else if (hoverTensionSegment >= 0)
        readout = "Bend " + juce::String(juce::roundToInt(points[static_cast<size_t>(hoverTensionSegment)].tension * 100.0f)) + "%  (drag to bend, dbl-click reset)";
    else if (hovering)
        readout = "Click: add  |  Dbl-click: remove  |  Drag diamond: bend  |  Shift: snap  |  Right-click: menu";

    if (readout.isNotEmpty())
        drawShadowedText(g, readout, { plot.getX(), plot.getBottom() - 16.0f, plot.getWidth() - 4.0f, 14.0f },
                         juce::Justification::centredRight, font(10.0f), text.withAlpha(dragIndex >= 0 || hoverIndex >= 0 || tensionSegment >= 0 || hoverTensionSegment >= 0 ? 0.95f : 0.45f));
}

//==============================================================================
void CurveEditor::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showContextMenu();
        return;
    }

    const auto position = e.position;

    if (e.mods.isAltDown())
    {
        tensionSegment = hitTestSegment(position);
        if (tensionSegment >= 0)
        {
            pushUndo();
            tensionAtDragStart = curve.getPoints()[static_cast<size_t>(tensionSegment)].tension;
            dragStartY = position.y;
            repaint();
        }
        return;
    }

    dragIndex = hitTestPoint(position);
    if (dragIndex < 0)
    {
        tensionSegment = hitTestTensionHandle(position);
        if (tensionSegment >= 0)
        {
            pushUndo();
            tensionAtDragStart = curve.getPoints()[static_cast<size_t>(tensionSegment)].tension;
            dragStartY = position.y;
            repaint();
            return;
        }
    }

    pushUndo();

    if (dragIndex < 0 && getPlotArea().expanded(kHitRadius).contains(position))
    {
        const auto value = applySnap(fromScreen(position), e.mods.isShiftDown());
        dragIndex = curve.addPoint(value.x, value.y);
        if (dragIndex >= 0)
            commitChange();
    }

    repaint();
}

void CurveEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (tensionSegment >= 0)
    {
        const auto& points = curve.getPoints();
        const auto& a = points[static_cast<size_t>(tensionSegment)];
        const auto& b = points[static_cast<size_t>(tensionSegment + 1)];
        // Dragging up should bulge the segment upwards regardless of its direction.
        const float direction = b.y >= a.y ? -1.0f : 1.0f;
        const float delta = (dragStartY - e.position.y) / kTensionPixelsPerUnit;
        curve.setTension(tensionSegment, tensionAtDragStart + direction * delta);
        commitChange();
        return;
    }

    if (dragIndex < 0)
        return;

    const auto value = applySnap(fromScreen(e.position), e.mods.isShiftDown());

    curve.movePoint(dragIndex, value.x, value.y);
    commitChange();
}

void CurveEditor::mouseUp(const juce::MouseEvent&)
{
    if (!undoStack.empty() && undoStack.back() == curve)
        undoStack.pop_back(); // nothing changed, drop the snapshot

    dragIndex = -1;
    tensionSegment = -1;

    if (onHistoryChanged)
        onHistoryChanged();

    repaint();
}

void CurveEditor::mouseMove(const juce::MouseEvent& e)
{
    hovering = true;
    hoverPosition = e.position;
    const int hit = hitTestPoint(e.position);
    const int hitTension = hit < 0 ? hitTestTensionHandle(e.position) : -1;

    setMouseCursor(hit >= 0 ? juce::MouseCursor::DraggingHandCursor
                            : ((hitTension >= 0 || e.mods.isAltDown()) ? juce::MouseCursor::UpDownResizeCursor
                                                                       : juce::MouseCursor::CrosshairCursor));

    hoverIndex = hit;
    hoverTensionSegment = hitTension;
    repaint();
}

void CurveEditor::mouseExit(const juce::MouseEvent&)
{
    hovering = false;
    hoverIndex = -1;
    hoverTensionSegment = -1;
    repaint();
}

void CurveEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isAltDown())
    {
        const int segment = hitTestSegment(e.position);
        if (segment >= 0)
        {
            pushUndo();
            curve.setTension(segment, 0.0f);
            commitChange();
        }
        return;
    }

    const int hit = hitTestPoint(e.position);
    if (hit >= 0 && !curve.isEndpoint(hit))
    {
        pushUndo();
        curve.removePoint(hit);
        hoverIndex = -1;
        dragIndex = -1;
        commitChange();
        return;
    }

    const int hitTension = hitTestTensionHandle(e.position);
    if (hitTension >= 0)
    {
        pushUndo();
        curve.setTension(hitTension, 0.0f);
        commitChange();
    }
}

bool CurveEditor::keyPressed(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();

    if (key.getKeyCode() == 'Z' && mods.isCommandDown())
    {
        mods.isShiftDown() ? redo() : undo();
        return true;
    }

    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && hoverIndex >= 0 && !curve.isEndpoint(hoverIndex))
    {
        pushUndo();
        curve.removePoint(hoverIndex);
        hoverIndex = -1;
        commitChange();
        return true;
    }

    return false;
}

void CurveEditor::showContextMenu()
{
    juce::PopupMenu shapes;
    const auto& factoryShapes = NDuck::DuckCurve::getFactoryShapes();
    for (int i = 0; i < static_cast<int>(factoryShapes.size()); ++i)
        shapes.addItem(100 + i, factoryShapes[static_cast<size_t>(i)].name);

    juce::PopupMenu gridMenu;
    for (size_t i = 0; i < kGridOptions.size(); ++i)
    {
        const int option = kGridOptions[i];
        gridMenu.addItem(200 + static_cast<int>(i), juce::String(option) + " steps", true, option == gridDivisions);
    }

    juce::PopupMenu menu;
    menu.addSubMenu("Shapes", shapes);
    menu.addSubMenu("Grid lines", gridMenu);
    menu.addSeparator();
    menu.addItem(1, "Invert (up/down)");
    menu.addItem(2, "Flip (left/right)");
    menu.addItem(3, "Straighten all segments");
    menu.addSeparator();
    menu.addItem(4, "Undo", canUndo());
    menu.addItem(5, "Redo", canRedo());

    juce::Component::SafePointer<CurveEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [safe] (int result)
    {
        if (safe == nullptr || result == 0)
            return;

        auto& self = *safe;
        if (result >= 100 && result < 200)
            self.applyShape(result - 100);
        else if (result >= 200 && result < 300)
        {
            self.setGridDivisions(kGridOptions[static_cast<size_t>(result - 200)]);
            if (self.onGridChanged)
                self.onGridChanged(self.gridDivisions);
        }
        else if (result == 1)
            self.invert();
        else if (result == 2)
            self.flip();
        else if (result == 3)
        {
            self.pushUndo();
            for (int i = 0; i < self.curve.getNumPoints() - 1; ++i)
                self.curve.setTension(i, 0.0f);
            self.commitChange();
        }
        else if (result == 4)
            self.undo();
        else if (result == 5)
            self.redo();
    });
}

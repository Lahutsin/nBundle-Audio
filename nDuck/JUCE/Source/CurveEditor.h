#pragma once

#include <array>
#include <functional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DuckCurve.h"

/** Interactive breakpoint editor for the duck curve.

    - click on empty space: add a point and drag it
    - drag a point: move it freely (the grid is only a visual guide, nothing snaps to it)
    - double-click a point: remove it
    - Alt/Option + drag on a segment: bend it; Alt + double-click: straighten
    - right-click: shapes, invert, flip, grid
    - Cmd/Ctrl+Z, Shift+Cmd/Ctrl+Z: undo / redo; Delete: remove hovered point */
class CurveEditor : public juce::Component
{
public:
    CurveEditor();

    void setCurve(const NDuck::DuckCurve& newCurve);
    const NDuck::DuckCurve& getCurve() const noexcept { return curve; }

    void setGridDivisions(int divisions);
    int getGridDivisions() const noexcept { return gridDivisions; }
    void setGridY(int divisions);
    int getGridY() const noexcept { return gridY; }
    void setSnapEnabled(bool enabled);
    bool isSnapEnabled() const noexcept { return snapEnabled; }
    juce::Rectangle<float> getPlotArea() const;
    void setDepth(float newDepth);
    void setPlayhead(float phase, float duckGain, bool visible);

    void applyShape(int shapeIndex);
    void invert();
    void flip();
    void undo();
    void redo();
    bool canUndo() const noexcept { return !undoStack.empty(); }
    bool canRedo() const noexcept { return !redoStack.empty(); }

    std::function<void(const NDuck::DuckCurve&)> onCurveChanged;
    std::function<void(int)> onGridChanged;
    std::function<void()> onHistoryChanged;
    /** Draws the scope behind the curve (PRE/POST waveforms), given the plot area. */
    std::function<void(juce::Graphics&, juce::Rectangle<float>)> paintBackground;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

    static constexpr std::array<int, 5> kGridOptions { 4, 8, 16, 32, 64 };
    static constexpr std::array<int, 5> kGridYOptions { 2, 4, 8, 12, 16 };

private:
    juce::Point<float> toScreen(float x, float y) const;
    juce::Point<float> fromScreen(juce::Point<float> position) const;
    int hitTestPoint(juce::Point<float> position) const;
    int hitTestTensionHandle(juce::Point<float> position) const;
    int hitTestSegment(juce::Point<float> position) const;
    bool getTensionHandlePos(int segmentIndex, juce::Point<float>& screenPos) const;
    juce::Point<float> applySnap(juce::Point<float> value, bool shiftHeld) const noexcept;
    static float magnetY(float y) noexcept;
    void pushUndo();
    void commitChange();
    void showContextMenu();
    juce::Path buildCurvePath(float depthAmount) const;

    NDuck::DuckCurve curve;
    std::vector<NDuck::DuckCurve> undoStack;
    std::vector<NDuck::DuckCurve> redoStack;

    int gridDivisions { 4 };
    int gridY { 4 };
    bool snapEnabled { false };
    float depth { 1.0f };
    float playPhase { 0.0f };
    float playGain { 1.0f };
    bool playVisible { false };

    int dragIndex { -1 };
    int tensionSegment { -1 };
    int hoverTensionSegment { -1 };
    float tensionAtDragStart { 0.0f };
    float dragStartY { 0.0f };
    int hoverIndex { -1 };
    juce::Point<float> hoverPosition;
    bool hovering { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CurveEditor)
};

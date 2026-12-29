#include "DuckCurve.h"
#include <algorithm>
#include <cmath>

namespace NMBDuck
{
namespace
{
constexpr float kTensionScale = 8.0f;

std::vector<DuckCurve::Point> stepGate(int steps, float duty)
{
    std::vector<DuckCurve::Point> result;
    const float stepWidth = 1.0f / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i)
    {
        const float start = static_cast<float>(i) * stepWidth;
        const float openEnd = start + stepWidth * duty;
        if (i > 0)
            result.push_back({ start, 0.0f, 0.0f });
        result.push_back({ start, 1.0f, 0.0f });
        result.push_back({ openEnd, 1.0f, 0.0f });
        result.push_back({ openEnd, 0.0f, 0.0f });
    }
    result.push_back({ 1.0f, 0.0f, 0.0f });
    return result;
}
} // namespace

DuckCurve::DuckCurve()
    : DuckCurve(getFactoryShapes().front().points)
{
}

DuckCurve::DuckCurve(std::vector<Point> newPoints)
    : points(std::move(newPoints))
{
    sanitise();
}

void DuckCurve::setPoints(std::vector<Point> newPoints)
{
    points = std::move(newPoints);
    sanitise();
}

void DuckCurve::sanitise()
{
    for (auto& pt : points)
    {
        pt.x = juce::jlimit(0.0f, 1.0f, std::isfinite(pt.x) ? pt.x : 0.0f);
        pt.y = juce::jlimit(0.0f, 1.0f, std::isfinite(pt.y) ? pt.y : 1.0f);
        pt.tension = juce::jlimit(-1.0f, 1.0f, std::isfinite(pt.tension) ? pt.tension : 0.0f);
    }

    std::stable_sort(points.begin(), points.end(), [](const Point& a, const Point& b) { return a.x < b.x; });

    if (points.size() > static_cast<size_t>(kMaxPoints))
    {
        const auto last = points.back();
        points.resize(static_cast<size_t>(kMaxPoints - 1));
        points.push_back(last);
    }

    if (points.empty())
        points = { { 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } };
    else if (points.size() == 1)
        points = { { 0.0f, points.front().y, 0.0f }, { 1.0f, points.front().y, 0.0f } };

    points.front().x = 0.0f;
    points.back().x = 1.0f;
    points.back().tension = 0.0f;
}

float DuckCurve::shapeSegment(float t, float tension) noexcept
{
    t = juce::jlimit(0.0f, 1.0f, t);
    const float c = tension * kTensionScale;
    if (std::abs(c) < 1.0e-3f)
        return t;
    return (std::exp(c * t) - 1.0f) / (std::exp(c) - 1.0f);
}

int DuckCurve::findSegment(float x) const noexcept
{
    const int last = getNumPoints() - 2;
    for (int i = 0; i <= last; ++i)
        if (x < points[static_cast<size_t>(i + 1)].x)
            return i;
    return last;
}

float DuckCurve::evaluate(float x) const noexcept
{
    x = juce::jlimit(0.0f, 1.0f, x);
    if (x >= 1.0f)
        return points.back().y;

    const int seg = findSegment(x);
    const auto& a = points[static_cast<size_t>(seg)];
    const auto& b = points[static_cast<size_t>(seg + 1)];
    const float width = b.x - a.x;
    if (width <= 0.0f)
        return b.y;

    const float t = (x - a.x) / width;
    return a.y + (b.y - a.y) * shapeSegment(t, a.tension);
}

void DuckCurve::renderLut(Lut& lut) const noexcept
{
    for (int i = 0; i <= kLutSize; ++i)
        lut[static_cast<size_t>(i)] = evaluate(static_cast<float>(i) / static_cast<float>(kLutSize));
}

int DuckCurve::addPoint(float x, float y)
{
    if (getNumPoints() >= kMaxPoints)
        return -1;
    x = juce::jlimit(0.0f, 1.0f, x);
    y = juce::jlimit(0.0f, 1.0f, y);
    const int insertAt = juce::jlimit(1, getNumPoints() - 1, findSegment(x) + 1);
    points.insert(points.begin() + insertAt, Point { x, y, 0.0f });
    return insertAt;
}

bool DuckCurve::removePoint(int index)
{
    if (index <= 0 || index >= getNumPoints() - 1 || getNumPoints() <= 2)
        return false;
    points.erase(points.begin() + index);
    return true;
}

DuckCurve::Point DuckCurve::movePoint(int index, float x, float y)
{
    if (!juce::isPositiveAndBelow(index, getNumPoints()))
        return {};

    auto& pt = points[static_cast<size_t>(index)];
    pt.y = juce::jlimit(0.0f, 1.0f, y);
    if (index == 0)
        pt.x = 0.0f;
    else if (index == getNumPoints() - 1)
        pt.x = 1.0f;
    else
        pt.x = juce::jlimit(points[static_cast<size_t>(index - 1)].x, points[static_cast<size_t>(index + 1)].x, x);
    return pt;
}

void DuckCurve::setTension(int segmentIndex, float tension)
{
    if (juce::isPositiveAndBelow(segmentIndex, getNumPoints() - 1))
        points[static_cast<size_t>(segmentIndex)].tension = juce::jlimit(-1.0f, 1.0f, tension);
}

void DuckCurve::invert()
{
    for (auto& pt : points)
        pt.y = 1.0f - pt.y;
}

void DuckCurve::flipHorizontally()
{
    std::vector<Point> flipped;
    flipped.reserve(points.size());
    for (int i = getNumPoints() - 1; i >= 0; --i)
    {
        const auto& pt = points[static_cast<size_t>(i)];
        const float tension = (i > 0) ? -points[static_cast<size_t>(i - 1)].tension : 0.0f;
        flipped.push_back({ 1.0f - pt.x, pt.y, tension });
    }
    points = std::move(flipped);
    sanitise();
}

juce::ValueTree DuckCurve::toValueTree() const
{
    juce::ValueTree tree(kTreeType);
    for (const auto& pt : points)
    {
        juce::ValueTree node("PT");
        node.setProperty("x", pt.x, nullptr);
        node.setProperty("y", pt.y, nullptr);
        node.setProperty("t", pt.tension, nullptr);
        tree.appendChild(node, nullptr);
    }
    return tree;
}

DuckCurve DuckCurve::fromValueTree(const juce::ValueTree& tree)
{
    if (!tree.isValid() || !tree.hasType(kTreeType) || tree.getNumChildren() < 2)
        return {};
    std::vector<Point> loaded;
    for (const auto& node : tree)
    {
        loaded.push_back({ static_cast<float>(node.getProperty("x", 0.0f)),
                           static_cast<float>(node.getProperty("y", 1.0f)),
                           static_cast<float>(node.getProperty("t", 0.0f)) });
    }
    return DuckCurve(std::move(loaded));
}

const std::vector<DuckCurve::Shape>& DuckCurve::getFactoryShapes()
{
    static const std::vector<Shape> shapes {
        { "Classic Pump",    { { 0.0f, 0.0f, -0.55f }, { 0.55f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Sub Clean",       { { 0.0f, 0.0f, 0.0f },   { 0.16f, 0.0f, -0.45f }, { 0.45f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Short Duck",      { { 0.0f, 0.0f, -0.50f }, { 0.24f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Long Duck",       { { 0.0f, 0.0f, -0.35f }, { 0.85f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Gentle Dip",      { { 0.0f, 0.45f, -0.45f }, { 0.48f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Hard Cut",        { { 0.0f, 0.0f, 0.0f },   { 0.30f, 0.0f, 0.0f }, { 0.30f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Soft Swell",      { { 0.0f, 0.0f, 0.35f },  { 1.0f, 1.0f, 0.0f } } },
        { "Tail Duck",       { { 0.0f, 1.0f, 0.0f },   { 0.55f, 1.0f, 0.40f }, { 0.85f, 0.0f, -0.40f }, { 1.0f, 1.0f, 0.0f } } },
        { "Double Pump",     { { 0.0f, 0.0f, -0.55f }, { 0.30f, 1.0f, 0.0f }, { 0.50f, 1.0f, 0.0f }, { 0.50f, 0.0f, -0.55f }, { 0.80f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Gate 1/16",       stepGate(4, 0.5f) },
        { "Flat Unity",      { { 0.0f, 1.0f, 0.0f },   { 1.0f, 1.0f, 0.0f } } }
    };
    return shapes;
}

DuckCurve DuckCurve::fromShape(int index)
{
    const auto& shapes = getFactoryShapes();
    return DuckCurve(shapes[static_cast<size_t>(juce::jlimit(0, static_cast<int>(shapes.size()) - 1, index))].points);
}
} // namespace NMBDuck

#include "DuckCurve.h"

#include <algorithm>
#include <cmath>

namespace NDuck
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
    for (auto& p : points)
    {
        p.x = juce::jlimit(0.0f, 1.0f, std::isfinite(p.x) ? p.x : 0.0f);
        p.y = juce::jlimit(0.0f, 1.0f, std::isfinite(p.y) ? p.y : 1.0f);
        p.tension = juce::jlimit(-1.0f, 1.0f, std::isfinite(p.tension) ? p.tension : 0.0f);
    }

    std::stable_sort(points.begin(), points.end(), [] (const Point& a, const Point& b) { return a.x < b.x; });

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

    const int segment = findSegment(x);
    const auto& a = points[static_cast<size_t>(segment)];
    const auto& b = points[static_cast<size_t>(segment + 1)];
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

    auto& p = points[static_cast<size_t>(index)];
    p.y = juce::jlimit(0.0f, 1.0f, y);

    if (index == 0)
        p.x = 0.0f;
    else if (index == getNumPoints() - 1)
        p.x = 1.0f;
    else
        p.x = juce::jlimit(points[static_cast<size_t>(index - 1)].x, points[static_cast<size_t>(index + 1)].x, x);

    return p;
}

void DuckCurve::setTension(int segmentIndex, float tension)
{
    if (juce::isPositiveAndBelow(segmentIndex, getNumPoints() - 1))
        points[static_cast<size_t>(segmentIndex)].tension = juce::jlimit(-1.0f, 1.0f, tension);
}

void DuckCurve::invert()
{
    // y -> 1 - y mirrors each segment vertically; the shaping function is unchanged.
    for (auto& p : points)
        p.y = 1.0f - p.y;
}

void DuckCurve::flipHorizontally()
{
    // Reversing time maps s(t) to 1 - s(1 - t), which is the same family with -tension.
    std::vector<Point> flipped;
    flipped.reserve(points.size());

    for (int i = getNumPoints() - 1; i >= 0; --i)
    {
        const auto& p = points[static_cast<size_t>(i)];
        const float tension = i > 0 ? -points[static_cast<size_t>(i - 1)].tension : 0.0f;
        flipped.push_back({ 1.0f - p.x, p.y, tension });
    }

    points = std::move(flipped);
    sanitise();
}

juce::ValueTree DuckCurve::toValueTree() const
{
    juce::ValueTree tree(kTreeType);

    for (const auto& p : points)
    {
        juce::ValueTree node("PT");
        node.setProperty("x", p.x, nullptr);
        node.setProperty("y", p.y, nullptr);
        node.setProperty("t", p.tension, nullptr);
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
        loaded.push_back({ static_cast<float>(node.getProperty("x", 0.0f)),
                           static_cast<float>(node.getProperty("y", 1.0f)),
                           static_cast<float>(node.getProperty("t", 0.0f)) });

    return DuckCurve(std::move(loaded));
}

const std::vector<DuckCurve::Shape>& DuckCurve::getFactoryShapes()
{
    static const std::vector<Shape> shapes {
        { "Classic Pump", { { 0.0f, 0.0f, -0.55f }, { 0.55f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Short Duck", { { 0.0f, 0.0f, -0.5f }, { 0.22f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Long Duck", { { 0.0f, 0.0f, -0.35f }, { 0.85f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Hold & Release", { { 0.0f, 0.0f, 0.0f }, { 0.18f, 0.0f, -0.45f }, { 0.6f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Gentle Dip", { { 0.0f, 0.45f, -0.5f }, { 0.5f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Hard Cut", { { 0.0f, 0.0f, 0.0f }, { 0.3f, 0.0f, 0.0f }, { 0.3f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Soft Swell", { { 0.0f, 0.0f, 0.35f }, { 1.0f, 1.0f, 0.0f } } },
        { "Sine Dip", { { 0.0f, 1.0f, 0.3f }, { 0.25f, 0.5f, -0.3f }, { 0.5f, 0.0f, 0.3f }, { 0.75f, 0.5f, -0.3f }, { 1.0f, 1.0f, 0.0f } } },
        { "Double Pump", { { 0.0f, 0.0f, -0.55f }, { 0.3f, 1.0f, 0.0f }, { 0.5f, 1.0f, 0.0f }, { 0.5f, 0.0f, -0.55f }, { 0.8f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } },
        { "Gate 1/16", stepGate(4, 0.5f) },
    };

    return shapes;
}

DuckCurve DuckCurve::fromShape(int index)
{
    const auto& shapes = getFactoryShapes();
    return DuckCurve(shapes[static_cast<size_t>(juce::jlimit(0, static_cast<int>(shapes.size()) - 1, index))].points);
}
} // namespace NDuck

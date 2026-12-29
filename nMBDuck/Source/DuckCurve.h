#pragma once

#include <array>
#include <vector>
#include <juce_data_structures/juce_data_structures.h>

namespace NMBDuck
{
/** Breakpoint envelope describing one ducking cycle per band.
    x in [0, 1] is normalized cycle phase, y in [0, 1] is gain (1 = untouched, 0 = full duck).
    tension in [-1, 1] shapes the segment leaving each point. */
class DuckCurve
{
public:
    struct Point
    {
        float x { 0.0f };
        float y { 1.0f };
        float tension { 0.0f };

        bool operator==(const Point& other) const noexcept
        {
            return x == other.x && y == other.y && tension == other.tension;
        }
    };

    static constexpr int kMaxPoints = 64;
    static constexpr int kLutSize = 4096;
    using Lut = std::array<float, kLutSize + 1>;
    static constexpr const char* kTreeType = "BAND_CURVE";

    DuckCurve();
    explicit DuckCurve(std::vector<Point> points);

    const std::vector<Point>& getPoints() const noexcept { return points; }
    int getNumPoints() const noexcept { return static_cast<int>(points.size()); }
    void setPoints(std::vector<Point> newPoints);

    float evaluate(float x) const noexcept;
    void renderLut(Lut& lut) const noexcept;

    int addPoint(float x, float y);
    bool removePoint(int index);
    Point movePoint(int index, float x, float y);
    void setTension(int segmentIndex, float tension);
    int findSegment(float x) const noexcept;
    bool isEndpoint(int index) const noexcept { return index == 0 || index == getNumPoints() - 1; }

    void invert();
    void flipHorizontally();

    juce::ValueTree toValueTree() const;
    static DuckCurve fromValueTree(const juce::ValueTree& tree);

    bool operator==(const DuckCurve& other) const noexcept { return points == other.points; }
    bool operator!=(const DuckCurve& other) const noexcept { return !(*this == other); }

    static float shapeSegment(float t, float tension) noexcept;

    struct Shape
    {
        const char* name;
        std::vector<Point> points;
    };

    static const std::vector<Shape>& getFactoryShapes();
    static DuckCurve fromShape(int index);

private:
    void sanitise();
    std::vector<Point> points;
};

inline float lookupLut(const DuckCurve::Lut& lut, float phase) noexcept
{
    const float scaled = juce::jlimit(0.0f, 1.0f, phase) * static_cast<float>(DuckCurve::kLutSize);
    const int idx = juce::jmin(static_cast<int>(scaled), DuckCurve::kLutSize - 1);
    const float frac = scaled - static_cast<float>(idx);
    return lut[static_cast<size_t>(idx)] + (lut[static_cast<size_t>(idx + 1)] - lut[static_cast<size_t>(idx)]) * frac;
}
} // namespace NMBDuck

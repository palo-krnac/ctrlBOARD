#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

namespace ctrlboard::core {

// Every length in a board is a whole number of nanometres, so positions are
// exact and two files never differ by rounding.
using Coord = std::int64_t;

constexpr Coord kNmPerMm = 1'000'000;

inline Coord fromMm(double mm) { return static_cast<Coord>(std::llround(mm * 1e6)); }
inline double toMm(Coord value) { return static_cast<double>(value) / 1e6; }
inline double toMm(double value) { return value / 1e6; }

struct Point {
    Coord x = 0;
    Coord y = 0;
    bool operator==(const Point&) const = default;
};

// A point for geometry calculations, in nanometres.
struct Vec2 {
    double x = 0;
    double y = 0;
};

inline Vec2 toVec(Point p) { return {static_cast<double>(p.x), static_cast<double>(p.y)}; }

// The outline of a piece of copper. Two kinds cover tracks, vias and pads:
//   Capsule  every point within `r` of the segment a-b (a == b gives a circle)
//   Rect     the axis-aligned rectangle with corners a (min) and b (max)
struct Shape {
    enum class Kind { Capsule, Rect, Polygon };
    Kind kind = Kind::Capsule;
    Vec2 a;
    Vec2 b;
    double r = 0;
    std::vector<Vec2> points;  // Polygon: its corners in order; it may have dents, it must not cross itself

    static Shape capsule(Vec2 a, Vec2 b, double r) { return {Kind::Capsule, a, b, r, {}}; }
    static Shape circle(Vec2 centre, double r) { return {Kind::Capsule, centre, centre, r, {}}; }
    static Shape rect(Vec2 min, Vec2 max) { return {Kind::Rect, min, max, 0, {}}; }
    // A rectangle with round corners: a and b are its outer box, r the radius of the corners.
    static Shape roundRect(Vec2 min, Vec2 max, double radius) { return {Kind::Rect, min, max, radius, {}}; }
    static Shape polygon(std::vector<Vec2> corners) { return {Kind::Polygon, {}, {}, 0, std::move(corners)}; }

    // Bounding box.
    Vec2 min() const;
    Vec2 max() const;
};

// Gap between a point and a shape; 0 when the point is inside.
double distance(Vec2 point, const Shape& shape);

// Gap between two shapes; 0 when they touch or overlap.
double distance(const Shape& first, const Shape& second);

// Distance between two segments; 0 when they cross.
double segmentDistance(Vec2 a, Vec2 b, Vec2 c, Vec2 d);

double pointSegmentDistance(Vec2 p, Vec2 a, Vec2 b);

// True when `point` is inside the closed polygon.
bool insidePolygon(Vec2 point, const std::vector<Point>& polygon);

}  // namespace ctrlboard::core

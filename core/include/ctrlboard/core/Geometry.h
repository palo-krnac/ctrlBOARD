#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ctrlboard::core {

// Every length in a board is a whole number of nanometres, so positions are
// exact and two files never differ by rounding.
using Coord = std::int64_t;

constexpr Coord kNmPerMm = 1'000'000;

// The furthest place there is: 100 m. A file with a number beyond it (damaged, or no board at all) must not lead to
// sums that do not fit; what is no number becomes 0.
constexpr Coord kFurthest = 100'000 * kNmPerMm;
inline Coord toCoord(double nm) {
    if (!(nm > -static_cast<double>(kFurthest))) return nm == nm ? -kFurthest : 0;
    return nm < static_cast<double>(kFurthest) ? static_cast<Coord>(std::llround(nm)) : kFurthest;
}
inline Coord fromMm(double mm) { return toCoord(mm * 1e6); }
inline double toMm(Coord value) { return static_cast<double>(value) / 1e6; }
inline double toMm(double value) { return value / 1e6; }

struct Point {
    Coord x = 0;
    Coord y = 0;
    bool operator==(const Point&) const = default;
};

// Which side of the line from `a` to `b` a point lies on: more than 0 left, less right, 0 on it. Exact for anything a
// board holds; farther apart (more than 2 m) the products would not fit into whole numbers and are rounded.
inline double crossOf(Point a, Point b, Point p) {
    const Coord dx = b.x - a.x, dy = b.y - a.y, px = p.x - a.x, py = p.y - a.y, fits = 2'000'000'000;
    const auto small = [](Coord v, Coord most) { return v <= most && v >= -most; };
    if (small(dx, fits) && small(dy, fits) && small(px, fits) && small(py, fits)) return static_cast<double>(dx * py - dy * px);
    return static_cast<double>(dx) * static_cast<double>(py) - static_cast<double>(dy) * static_cast<double>(px);
}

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
    // A rectangle with round corners: a and b are its outer box, r the radius of the corners, half the shorter side at most.
    static Shape roundRect(Vec2 min, Vec2 max, double radius) {
        return {Kind::Rect, min, max, std::max(0.0, std::min({radius, (max.x - min.x) / 2, (max.y - min.y) / 2})), {}};
    }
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

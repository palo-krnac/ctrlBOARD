#include "ctrlboard/core/Geometry.h"

#include <algorithm>

namespace ctrlboard::core {
namespace {

double cross(Vec2 o, Vec2 a, Vec2 b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }

bool segmentsCross(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
    const double d1 = cross(c, d, a);
    const double d2 = cross(c, d, b);
    const double d3 = cross(a, b, c);
    const double d4 = cross(a, b, d);
    return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
}

bool inside(Vec2 p, const Shape& rect) {
    return p.x >= rect.a.x && p.x <= rect.b.x && p.y >= rect.a.y && p.y <= rect.b.y;
}

double pointRect(Vec2 p, const Shape& rect) {
    const double dx = std::max({rect.a.x - p.x, 0.0, p.x - rect.b.x});
    const double dy = std::max({rect.a.y - p.y, 0.0, p.y - rect.b.y});
    return std::sqrt(dx * dx + dy * dy);   // nanometres of a board: no danger of overflow, and hypot takes three times as long
}

double segmentRect(Vec2 a, Vec2 b, const Shape& rect) {
    if (inside(a, rect) || inside(b, rect)) {
        return 0;
    }
    const Vec2 corners[4] = {rect.a, {rect.b.x, rect.a.y}, rect.b, {rect.a.x, rect.b.y}};
    double best = 1e300;
    for (int i = 0; i < 4; ++i) {
        best = std::min(best, segmentDistance(a, b, corners[i], corners[(i + 1) % 4]));
    }
    return best;
}

}  // namespace

Vec2 Shape::min() const {
    if (kind == Kind::Polygon) {
        Vec2 low = points.empty() ? Vec2{} : points.front();
        for (Vec2 p : points) low = {std::min(low.x, p.x), std::min(low.y, p.y)};
        return low;
    }
    if (kind == Kind::Rect) {
        return a;
    }
    return {std::min(a.x, b.x) - r, std::min(a.y, b.y) - r};
}

Vec2 Shape::max() const {
    if (kind == Kind::Polygon) {
        Vec2 high = points.empty() ? Vec2{} : points.front();
        for (Vec2 p : points) high = {std::max(high.x, p.x), std::max(high.y, p.y)};
        return high;
    }
    if (kind == Kind::Rect) {
        return b;
    }
    return {std::max(a.x, b.x) + r, std::max(a.y, b.y) + r};
}

bool insidePolygon(Vec2 point, const std::vector<Point>& polygon) {
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Vec2 a = toVec(polygon[i]);
        const Vec2 b = toVec(polygon[j]);
        if ((a.y > point.y) != (b.y > point.y) &&
            point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
    }
    return inside;
}

double pointSegmentDistance(Vec2 p, Vec2 a, Vec2 b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double length2 = dx * dx + dy * dy;
    double t = 0;
    if (length2 > 0) {
        t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length2, 0.0, 1.0);
    }
    const double offX = p.x - (a.x + t * dx), offY = p.y - (a.y + t * dy);
    return std::sqrt(offX * offX + offY * offY);
}

double segmentDistance(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
    if (segmentsCross(a, b, c, d)) {
        return 0;
    }
    return std::min({pointSegmentDistance(a, c, d), pointSegmentDistance(b, c, d),
                     pointSegmentDistance(c, a, b), pointSegmentDistance(d, a, b)});
}

namespace {
// A rectangle with round corners is its inner rectangle grown by the radius of the corners.
Shape inner(const Shape& rect) {
    return Shape::rect({rect.a.x + rect.r, rect.a.y + rect.r}, {rect.b.x - rect.r, rect.b.y - rect.r});
}
}  // namespace

namespace {

bool insideCorners(Vec2 point, const std::vector<Vec2>& corners) {
    bool in = false;
    for (std::size_t i = 0, j = corners.size() - 1; i < corners.size(); j = i++) {
        const Vec2 a = corners[i], b = corners[j];
        if ((a.y > point.y) != (b.y > point.y) && point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x) {
            in = !in;
        }
    }
    return in;
}

// Gap between a polygon and a segment thickened by nothing; 0 when they touch or one holds the other. A polygon of
// one or two corners is a point or a line: it has no area, but it is there. Only one without corners is nowhere.
double polygonSegment(const std::vector<Vec2>& corners, Vec2 a, Vec2 b) {
    if (corners.empty()) return 1e300;
    if (insideCorners(a, corners)) return 0;
    double best = 1e300;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        best = std::min(best, segmentDistance(a, b, corners[i], corners[(i + 1) % corners.size()]));
    }
    return best;
}

double polygonPolygon(const std::vector<Vec2>& one, const std::vector<Vec2>& two) {
    if (one.empty() || two.empty()) return 1e300;
    if (insideCorners(one.front(), two) || insideCorners(two.front(), one)) return 0;
    double best = 1e300;
    for (std::size_t i = 0; i < one.size(); ++i) {
        best = std::min(best, polygonSegment(two, one[i], one[(i + 1) % one.size()]));
    }
    return best;
}

std::vector<Vec2> cornersOf(const Shape& rect) {
    return {rect.a, {rect.b.x, rect.a.y}, rect.b, {rect.a.x, rect.b.y}};
}

}  // namespace

double distance(Vec2 point, const Shape& shape) {
    if (shape.kind == Shape::Kind::Polygon) {
        return polygonSegment(shape.points, point, point);
    }
    if (shape.kind == Shape::Kind::Rect) {
        return shape.r > 0 ? std::max(0.0, pointRect(point, inner(shape)) - shape.r) : pointRect(point, shape);
    }
    return std::max(0.0, pointSegmentDistance(point, shape.a, shape.b) - shape.r);
}

double distance(const Shape& first, const Shape& second) {
    if (first.kind == Shape::Kind::Polygon || second.kind == Shape::Kind::Polygon) {
        const Shape& polygon = first.kind == Shape::Kind::Polygon ? first : second;
        const Shape& other = first.kind == Shape::Kind::Polygon ? second : first;
        if (other.kind == Shape::Kind::Polygon) {
            return polygonPolygon(polygon.points, other.points);
        }
        if (other.kind == Shape::Kind::Rect) {
            return std::max(0.0, polygonPolygon(polygon.points, cornersOf(inner(other))) - other.r);
        }
        return std::max(0.0, polygonSegment(polygon.points, other.a, other.b) - other.r);
    }
    const bool firstRect = first.kind == Shape::Kind::Rect;
    const bool secondRect = second.kind == Shape::Kind::Rect;
    if (firstRect && secondRect) {
        const Shape one = inner(first), two = inner(second);
        const double dx = std::max({two.a.x - one.b.x, 0.0, one.a.x - two.b.x});
        const double dy = std::max({two.a.y - one.b.y, 0.0, one.a.y - two.b.y});
        return std::max(0.0, std::hypot(dx, dy) - first.r - second.r);
    }
    if (firstRect) {
        return std::max(0.0, segmentRect(second.a, second.b, inner(first)) - second.r - first.r);
    }
    if (secondRect) {
        return std::max(0.0, segmentRect(first.a, first.b, inner(second)) - first.r - second.r);
    }
    return std::max(0.0, segmentDistance(first.a, first.b, second.a, second.b) - first.r - second.r);
}

}  // namespace ctrlboard::core

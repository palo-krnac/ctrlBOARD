#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <random>
#include <vector>

#include "ctrlboard/core/Geometry.h"

using namespace ctrlboard::core;
using Catch::Approx;

TEST_CASE("Lengths convert between millimetres and nanometres exactly") {
    REQUIRE(fromMm(0.1) == 100'000);
    REQUIRE(fromMm(-2.54) == -2'540'000);
    REQUIRE(toMm(fromMm(1.27)) == Approx(1.27));
}

TEST_CASE("Gap between two capsules") {
    const Shape a = Shape::capsule({0, 0}, {10, 0}, 1);
    const Shape b = Shape::capsule({0, 5}, {10, 5}, 1);
    REQUIRE(distance(a, b) == Approx(3));
    REQUIRE(distance(a, Shape::circle({5, 1.5}, 1)) == 0);  // overlapping
    REQUIRE(distance(Shape::capsule({0, -5}, {0, 5}, 0), Shape::capsule({-5, 0}, {5, 0}, 0)) == 0);  // crossing
}

TEST_CASE("Gap between a rectangle and other shapes") {
    const Shape rect = Shape::rect({0, 0}, {4, 2});
    REQUIRE(distance({2, 1}, rect) == 0);
    REQUIRE(distance({7, 6}, rect) == Approx(5));  // 3-4-5 from the corner
    REQUIRE(distance(rect, Shape::circle({6, 1}, 0.5)) == Approx(1.5));
    REQUIRE(distance(rect, Shape::rect({5, 0}, {6, 2})) == Approx(1));
    REQUIRE(distance(rect, Shape::capsule({-1, 1}, {5, 1}, 0.1)) == 0);  // a track across the pad
    REQUIRE(distance(rect, Shape::capsule({1, 1}, {3, 1}, 0.1)) == 0);   // a track inside the pad
}

TEST_CASE("Segments that lie on each other, touch, or are hardly any") {
    // Along one line: overlapping, one within the other, the same, end to end, and apart.
    REQUIRE(segmentDistance({0, 0}, {10, 0}, {5, 0}, {15, 0}) == 0);
    REQUIRE(segmentDistance({0, 0}, {10, 0}, {3, 0}, {4, 0}) == 0);
    REQUIRE(segmentDistance({0, 0}, {10, 0}, {10, 0}, {0, 0}) == 0);
    REQUIRE(segmentDistance({0, 0}, {10, 0}, {10, 0}, {20, 0}) == 0);
    REQUIRE(segmentDistance({0, 0}, {10, 0}, {13, 0}, {20, 0}) == Approx(3));
    REQUIRE(segmentDistance({0, 0}, {6, 8}, {9, 12}, {12, 16}) == Approx(5));   // on a slanted line
    // One point in common: an end on the middle, and two ends.
    REQUIRE(segmentDistance({0, 0}, {10, 0}, {5, 0}, {5, 7}) == 0);
    REQUIRE(segmentDistance({0, 0}, {10, 0}, {10, 0}, {12, 9}) == 0);
    REQUIRE(segmentDistance({0, 0}, {10, 10}, {5, 5}, {5, 50}) == 0);
    // Hardly out of parallel, over the length of a large board: 1 nm at one end, crossing in the middle.
    REQUIRE(segmentDistance({0, 0}, {5e8, 0}, {0, 1}, {5e8, 2}) == Approx(1));
    REQUIRE(segmentDistance({0, 0}, {5e8, 0}, {0, -1}, {5e8, 1}) == 0);
    REQUIRE(segmentDistance({0, 0}, {5e8, 0}, {0, 100'000}, {5e8, 100'001}) == Approx(100'000));
    // No length at all, and a nanometre.
    REQUIRE(segmentDistance({3, 4}, {3, 4}, {0, 0}, {0, 0}) == Approx(5));
    REQUIRE(segmentDistance({5, 3}, {5, 3}, {0, 0}, {10, 0}) == Approx(3));
    REQUIRE(segmentDistance({5, 0}, {5, 0}, {0, 0}, {10, 0}) == 0);
    REQUIRE(segmentDistance({0, 0}, {1, 0}, {0, 1}, {1, 1}) == Approx(1));
    REQUIRE(segmentDistance({0, 0}, {1, 1}, {0, 1}, {1, 0}) == 0);
}

TEST_CASE("A polygon with no area is still in the way") {
    const auto gap = [](std::vector<Vec2> corners, const Shape& other) {
        const Shape polygon = Shape::polygon(std::move(corners));
        const double one = distance(polygon, other), two = distance(other, polygon);
        REQUIRE(one == two);
        return one;
    };
    const Shape via = Shape::circle({0, 5}, 1);
    CHECK(gap({{0, 0}}, via) == Approx(4));                                // one corner
    CHECK(gap({{0, 0}, {10, 0}}, via) == Approx(4));                      // two
    CHECK(gap({{0, 0}, {5, 0}, {10, 0}}, via) == Approx(4));              // all on one line
    CHECK(gap({{0, 0}, {0, 0}, {0, 0}, {0, 0}}, via) == Approx(4));       // the same again and again
    CHECK(gap({{-5, 5}, {5, 5}}, via) == 0);                               // through the via
    CHECK(gap({{0, 0}, {10, 0}}, Shape::rect({2, 3}, {4, 6})) == Approx(3));
    CHECK(gap({{0, 0}, {10, 0}}, Shape::polygon({{2, 3}, {4, 3}, {4, 6}})) == Approx(3));
    CHECK(gap({{0, 0}, {10, 0}}, Shape::polygon({{3, 2}})) == Approx(2));
    CHECK(distance(Vec2{0, 3}, Shape::polygon({{0, 0}, {10, 0}})) == Approx(3));
    CHECK(gap({}, via) > 1e100);                                          // no corners: nothing is there
    // Corners given twice change nothing.
    const std::vector<Vec2> square = {{0, 0}, {10, 0}, {10, 10}, {0, 10}}, twice = {{0, 0}, {0, 0}, {10, 0}, {10, 0}, {10, 10}, {0, 10}, {0, 10}, {0, 0}};
    for (const Shape& other : {Shape::circle({15, 5}, 1), Shape::circle({5, 5}, 1), Shape::capsule({-3, -4}, {-3, 20}, 0.5), Shape::rect({12, 12}, {14, 14})}) {
        CHECK(gap(square, other) == Approx(gap(twice, other)).margin(1e-12));
    }
    // A copper area around a hole in it: the via in the hole touches nothing, the one on the copper does.
    const std::vector<Vec2> ring = {{0, 0}, {30, 0}, {30, 30}, {0, 30}, {0, 0}, {10, 10}, {10, 20}, {20, 20}, {20, 10}, {10, 10}};
    CHECK(gap(ring, Shape::circle({15, 15}, 1)) == Approx(4));
    CHECK(gap(ring, Shape::circle({5, 15}, 1)) == 0);
}

TEST_CASE("Round corners take half the shorter side at most") {
    const Shape pill = Shape::roundRect({0, 0}, {10, 4}, 50), capsule = Shape::capsule({2, 2}, {8, 2}, 2);
    CHECK(pill.r == 2);
    for (const Shape& other : {Shape::circle({13, 7}, 1), Shape::circle({5, 9}, 1), Shape::rect({-5, -5}, {-1, -1}), Shape::polygon({{12, 5}, {14, 5}, {14, 9}})}) {
        CHECK(distance(pill, other) == Approx(distance(capsule, other)).margin(1e-9));
    }
    CHECK(Shape::roundRect({0, 0}, {10, 4}, -1).r == 0);
}

TEST_CASE("Lengths out of reach are held within it, and what is no number is zero") {
    const double infinity = std::numeric_limits<double>::infinity();
    CHECK(fromMm(std::numeric_limits<double>::quiet_NaN()) == 0);
    CHECK(fromMm(infinity) == kFurthest);
    CHECK(fromMm(-infinity) == -kFurthest);
    CHECK(fromMm(std::numeric_limits<double>::max()) == kFurthest);
    CHECK(fromMm(100'000) == kFurthest);
    CHECK(fromMm(99'999.999999) == kFurthest - 1);
}

namespace {

// The gap between two segments found another way: it is a function without dents in both places along the segments,
// so the smallest is closed in on step by step. Crossing is decided in whole numbers.
double gapBySearch(Point a, Point b, Point c, Point d) {
    const auto side = [](Point o, Point p, Point q) {
        const Coord s = (p.x - o.x) * (q.y - o.y) - (p.y - o.y) * (q.x - o.x);
        return (s > 0) - (s < 0);
    };
    const auto within = [](Point o, Point p, Point q) {
        return std::min(o.x, p.x) <= q.x && q.x <= std::max(o.x, p.x) && std::min(o.y, p.y) <= q.y && q.y <= std::max(o.y, p.y);
    };
    const int s1 = side(a, b, c), s2 = side(a, b, d), s3 = side(c, d, a), s4 = side(c, d, b);
    if (s1 != s2 && s3 != s4) return 0;
    if ((s1 == 0 && within(a, b, c)) || (s2 == 0 && within(a, b, d)) || (s3 == 0 && within(c, d, a)) || (s4 == 0 && within(c, d, b))) return 0;
    const auto gapAt = [&](double s, double t) {
        return std::hypot(a.x + s * (b.x - a.x) - c.x - t * (d.x - c.x), a.y + s * (b.y - a.y) - c.y - t * (d.y - c.y));
    };
    const auto least = [](auto f) {
        double low = 0, high = 1;
        for (int i = 0; i < 60; ++i) {
            const double one = low + (high - low) / 3, two = high - (high - low) / 3;
            if (f(one) <= f(two)) high = two;
            else low = one;
        }
        return f((low + high) / 2);
    };
    return least([&](double s) { return least([&](double t) { return gapAt(s, t); }); });
}

// A shape as edges, how much they are thickened, and whether the inside counts.
struct Reference {
    Shape shape;
    std::vector<Point> corners;
    double r = 0;
    bool filled = false;
};

double referenceGap(const Reference& one, const Reference& two) {
    const auto holds = [](const Reference& s, Point p) {
        if (!s.filled) return false;
        // Whole turns around the point.
        int turns = 0;
        for (std::size_t i = 0; i < s.corners.size(); ++i) {
            const Point a = s.corners[i], b = s.corners[(i + 1) % s.corners.size()];
            const Coord side = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
            if (a.y <= p.y && b.y > p.y && side > 0) ++turns;
            if (a.y > p.y && b.y <= p.y && side < 0) --turns;
        }
        return turns != 0;
    };
    if (holds(one, two.corners.front()) || holds(two, one.corners.front())) return 0;
    double best = 1e300;
    for (std::size_t i = 0; i < one.corners.size(); ++i) {
        for (std::size_t j = 0; j < two.corners.size(); ++j) {
            best = std::min(best, gapBySearch(one.corners[i], one.corners[(i + 1) % one.corners.size()], two.corners[j], two.corners[(j + 1) % two.corners.size()]));
        }
    }
    return std::max(0.0, best - one.r - two.r);
}

}  // namespace

TEST_CASE("Gaps between random shapes agree with a search that knows nothing of them") {
    std::mt19937 random(20261223);
    const auto any = [&](Coord low, Coord high) { return std::uniform_int_distribution<Coord>(low, high)(random); };
    // Segments: small numbers, so that touching, lying on each other and no length at all come up often.
    for (int i = 0; i < 1500; ++i) {
        const Coord most = i % 2 ? 4 : 1000;
        std::array<Point, 4> p;
        for (Point& at : p) at = {any(-most, most), any(-most, most)};
        CAPTURE(p[0].x, p[0].y, p[1].x, p[1].y, p[2].x, p[2].y, p[3].x, p[3].y);
        REQUIRE(segmentDistance(toVec(p[0]), toVec(p[1]), toVec(p[2]), toVec(p[3])) == Approx(gapBySearch(p[0], p[1], p[2], p[3])).margin(1e-6 * static_cast<double>(most)));
    }
    const auto shape = [&](Coord most) {
        const Point at{any(-most, most), any(-most, most)};
        Reference made;
        const Coord w = any(1, most), h = any(1, most);
        switch (any(0, 4)) {
        case 0:
            made.r = static_cast<double>(any(0, most / 2));
            made.corners = {at, {any(-most, most), any(-most, most)}};
            made.shape = Shape::capsule(toVec(made.corners[0]), toVec(made.corners[1]), made.r);
            break;
        case 1:
            made.corners = {at, {at.x + w, at.y}, {at.x + w, at.y + h}, {at.x, at.y + h}};
            made.filled = true;
            made.shape = Shape::rect(toVec(made.corners[0]), toVec(made.corners[2]));
            break;
        case 2: {
            const Coord r = any(0, std::min(w, h) / 2);
            made.r = static_cast<double>(r);
            made.corners = {{at.x + r, at.y + r}, {at.x + w - r, at.y + r}, {at.x + w - r, at.y + h - r}, {at.x + r, at.y + h - r}};
            made.filled = true;
            made.shape = Shape::roundRect(toVec(at), {static_cast<double>(at.x + w), static_cast<double>(at.y + h)}, made.r);
            break;
        }
        default: {
            // A star with dents: its corners go once around, near and far, so it never crosses itself.
            const int count = static_cast<int>(any(3, 9));
            std::vector<Vec2> corners;
            for (int k = 0; k < count; ++k) {
                const double angle = 6.283185307179586 * k / count, reach = static_cast<double>(any(most / 8 + 1, most));
                made.corners.push_back({at.x + std::llround(reach * std::cos(angle)), at.y + std::llround(reach * std::sin(angle))});
                corners.push_back(toVec(made.corners.back()));
            }
            made.filled = true;
            made.shape = Shape::polygon(corners);
        }
        }
        return made;
    };
    for (int i = 0; i < 500; ++i) {
        const Coord most = i % 3 ? 1000 : 40;
        const Reference one = shape(most), two = shape(most);
        const double wanted = referenceGap(one, two);
        CAPTURE(i, static_cast<int>(one.shape.kind), static_cast<int>(two.shape.kind));
        REQUIRE(distance(one.shape, two.shape) == Approx(wanted).margin(1e-4));
        REQUIRE(distance(two.shape, one.shape) == Approx(wanted).margin(1e-4));
    }
}

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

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

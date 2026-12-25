#include "ctrlboard/core/Calc.h"
#include "ctrlboard/core/PowerLoss.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <cmath>
#include <functional>

#include "ctrlboard/core/StrokeFont.h"
#include <array>
#include <map>
#include <numeric>
#include <filesystem>
#include "ctrlboard/core/Model3d.h"
#include "ctrlboard/core/OutlineFont.h"
#include "ctrlboard/core/BasicLibrary.h"
#include "ctrlboard/core/Ipc7351.h"
#include "ctrlboard/core/Arrange.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Length.h"
#include "ctrlboard/drc/Drc.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/io/Outputs.h"
#include "helpers.h"

using namespace ctrlboard::core;

TEST_CASE("Pads follow the position, rotation and side of their footprint") {
    Footprint part = test::chip("R1", 10, 5);
    REQUIRE(padPosition(part, part.pads[0]) == Point{fromMm(9.2), fromMm(5)});

    part.rotation = 90;
    REQUIRE(padPosition(part, part.pads[0]) == Point{fromMm(10), fromMm(4.2)});
    // The pad is 0.8 x 0.9; turned a quarter it is 0.9 wide.
    const Shape turned = padShape(part, part.pads[0]);
    REQUIRE(turned.max().x - turned.min().x == fromMm(0.9));

    // Turned by 30 degrees a rectangle is the polygon of its corners: exact. With round corners it is a
    // stadium along its long side, which holds every corner and is far narrower than the circle around it.
    {
        Footprint slanted = test::chip("R9", 0, 0);
        slanted.pads[0].width = fromMm(3);
        slanted.pads[0].height = fromMm(0.6);
        slanted.pads[0].offset = {};
        slanted.rotation = 30;
        const double c = std::cos(30 * 3.14159265358979323846 / 180), s30 = std::sin(30 * 3.14159265358979323846 / 180);
        const Shape exact = padShape(slanted, slanted.pads[0]);
        REQUIRE(exact.kind == Shape::Kind::Polygon);
        REQUIRE(distance(Vec2{0, 0}, exact) == 0);
        // 0.5 mm to the side of its middle is 0.2 mm from its edge; 1 mm past its end, 1 mm away.
        REQUIRE(std::abs(distance(Vec2{-s30 * 0.5e6, c * 0.5e6}, exact) - 0.2e6) < 10);
        REQUIRE(std::abs(distance(Vec2{c * 2.5e6, s30 * 2.5e6}, exact) - 1e6) < 10);
        // Against a track that runs beside it, and one that crosses it.
        REQUIRE(std::abs(distance(exact, Shape::capsule({-s30 * 1e6 - c * 5e6, c * 1e6 - s30 * 5e6}, {-s30 * 1e6 + c * 5e6, c * 1e6 + s30 * 5e6}, 0.1e6)) - 0.6e6) < 10);
        REQUIRE(distance(exact, Shape::capsule({-5e6, -5e6}, {5e6, 5e6}, 0.1e6)) == 0);
        REQUIRE(distance(exact, Shape::rect({-0.1e6, -0.1e6}, {0.1e6, 0.1e6})) == 0);  // a box inside it
        REQUIRE(distance(exact, Shape::rect({-0.1e6, 2e6}, {0.1e6, 3e6})) > 1e6);

        slanted.pads[0].shape = PadShape::RoundRect;
        const Shape cover = padShape(slanted, slanted.pads[0]);
        // Round corners at an angle: the outline itself, not a stadium around it. The side is where it
        // was; the sharp corner of the plain rectangle now lies outside, by what the rounding takes off.
        REQUIRE(cover.kind == Shape::Kind::Polygon);
        REQUIRE(cover.points.size() == 24);
        REQUIRE(std::abs(distance(Vec2{-s30 * 0.5e6, c * 0.5e6}, cover) - 0.2e6) < 2000);
        REQUIRE(std::abs(distance(Vec2{c * 2.5e6, s30 * 2.5e6}, cover) - 1e6) < 2000);
        const Vec2 sharp{c * 1.5e6 - s30 * 0.3e6, s30 * 1.5e6 + c * 0.3e6};
        REQUIRE(distance(sharp, exact) < 10);
        REQUIRE(std::abs(distance(sharp, cover) - (std::sqrt(2.0) - 1) * 0.15e6) < 2000);

        // A pad with cut corners keeps its outline: the cut corner is free, the middle of the edge is not.
        Footprint cut = test::chip("R8", 0, 0);
        cut.pads[0].offset = {};
        cut.pads[0].shape = PadShape::Polygon;
        cut.pads[0].outline = {{-fromMm(1), -fromMm(0.5)}, {fromMm(1), -fromMm(0.5)}, {fromMm(1), 0}, {fromMm(0.5), fromMm(0.5)}, {-fromMm(1), fromMm(0.5)}};
        const Shape outline = padShape(cut, cut.pads[0]);
        REQUIRE(outline.points.size() == 5);
        REQUIRE(distance(Vec2{0.95e6, 0.45e6}, outline) > 0.2e6);
        REQUIRE(distance(Vec2{0.95e6, -0.45e6}, outline) == 0);
        // On the back the footprint is seen mirrored: the cut corner is on the left.
        cut.side = Side::Back;
        REQUIRE(distance(Vec2{-0.95e6, 0.45e6}, padShape(cut, cut.pads[0])) > 0.2e6);
        REQUIRE(distance(Vec2{0.95e6, 0.45e6}, padShape(cut, cut.pads[0])) == 0);
        // Grown by 0.1 mm every edge is 0.1 mm further out.
        cut.side = Side::Front;
        const std::vector<Point> grown = padCorners(cut, cut.pads[0], fromMm(0.1));
        REQUIRE(grown[0] == Point{-fromMm(1.1), -fromMm(0.6)});
        // A surface-mount pad on the far side of its footprint is on the other copper layer.
        Board board;
        board.setRectangularOutline(fromMm(20), fromMm(20));
        REQUIRE(padLayer(board, cut, cut.pads[0]) == 0);
        cut.pads[0].opposite = true;
        REQUIRE(padLayer(board, cut, cut.pads[0]) == board.copperLayers - 1);
    }

    part.rotation = 0;
    part.side = Side::Back;
    REQUIRE(padPosition(part, part.pads[0]) == Point{fromMm(10.8), fromMm(5)});

    Board board;
    REQUIRE(padLayer(board, part, part.pads[0]) == 1);
    board.copperLayers = 4;
    REQUIRE(padLayer(board, part, part.pads[0]) == 3);
    REQUIRE(board.layerName(1) == "In1.Cu");
    REQUIRE(board.findLayer("B.Cu") == 3);
}

TEST_CASE("Airwires show what is not connected yet") {
    Board board;
    board.footprints = {test::chip("R1", 5, 5), test::chip("R2", 10, 5), test::chip("R3", 30, 5)};
    test::connect(board, "A", "R1", "2");
    test::connect(board, "A", "R2", "1");
    test::connect(board, "A", "R3", "1");
    REQUIRE(findAirwires(board).size() == 2);

    // A track from pad to pad closes one of them.
    board.tracks.push_back({board.findNet("A"), 0, {fromMm(5.8), fromMm(5)}, {fromMm(9.2), fromMm(5)}, fromMm(0.25)});
    const std::vector<Airwire> open = findAirwires(board);
    REQUIRE(open.size() == 1);
    const bool toR3 = board.footprints[open[0].toFootprint].reference == "R3" ||
                      board.footprints[open[0].fromFootprint].reference == "R3";
    REQUIRE(toR3);

    // A track on the other layer does not connect surface-mount pads.
    board.tracks.back().layer = 1;
    REQUIRE(findAirwires(board).size() == 2);
}

TEST_CASE("Footprints line up by the edge of their pads and a locked one stays") {
    Board board;
    board.footprints = {test::chip("R1", 10, 5), test::chip("R2", 14, 9), test::chip("R3", 20, 2)};
    board.footprints[2].locked = true;
    const Coord left = padBounds(board.footprints[0]).left;

    REQUIRE(alignFootprints(board, {0, 1, 2}, Align::Left) == 1);
    REQUIRE(padBounds(board.footprints[1]).left == left);
    REQUIRE(board.footprints[2].position == Point{fromMm(20), fromMm(2)});

    REQUIRE(alignFootprints(board, {0, 1}, Align::CentreY) == 1);
    REQUIRE(board.footprints[1].position.y == fromMm(5));
    REQUIRE(alignFootprints(board, {0}, Align::Top) == 0);
}

TEST_CASE("Footprints spread evenly between the outermost two") {
    Board board;
    board.footprints = {test::chip("R1", 0, 0), test::chip("R2", 1, 3), test::chip("R3", 2, 5), test::chip("R4", 12, 1)};
    REQUIRE(distributeFootprints(board, {3, 1, 0, 2}, true) == 2);
    REQUIRE(board.footprints[1].position.x == fromMm(4));
    REQUIRE(board.footprints[2].position.x == fromMm(8));
    REQUIRE(board.footprints[1].position.y == fromMm(3));
    REQUIRE(distributeFootprints(board, {0, 1}, true) == 0);
}

TEST_CASE("An array repeats a footprint with new references and no nets") {
    Board board;
    board.nets = {{"", 0}, {"A", 0}};
    board.footprints = {test::chip("R1", 10, 5), test::chip("R7", 0, 0)};
    board.footprints[0].pads[0].net = 1;
    const std::vector<int> made = arrayFootprint(board, 0, 3, 2, fromMm(2), fromMm(-3));
    REQUIRE(made.size() == 5);
    REQUIRE(board.footprints[made[0]].reference == "R8");
    REQUIRE(board.footprints[made[0]].position == Point{fromMm(12), fromMm(5)});
    REQUIRE(board.footprints[made[4]].reference == "R12");
    REQUIRE(board.footprints[made[4]].position == Point{fromMm(14), fromMm(2)});
    REQUIRE(board.footprints[made[4]].pads[0].net == 0);
    REQUIRE(board.footprints[0].pads[0].net == 1);
    REQUIRE_THROWS(arrayFootprint(board, 0, 0, 1, 0, 0));
}

TEST_CASE("A pad can be a rectangle with round corners") {
    Footprint part;
    Pad pad;
    pad.name = "1";
    pad.shape = PadShape::RoundRect;
    pad.width = fromMm(2);
    pad.height = fromMm(1);
    pad.cornerRatio = 0.25;  // corners of 0.25 mm
    part.pads.push_back(pad);
    const Shape shape = padShape(part, part.pads[0]);
    CHECK(shape.kind == Shape::Kind::Rect);
    CHECK(shape.r == 250'000.0);
    // Its box is that of the plain rectangle; the very corner is cut away.
    CHECK(shape.max().x == 1'000'000.0);
    const Vec2 corner = {1'000'000.0, 500'000.0};
    CHECK(distance(corner, shape) > 100'000.0);
    CHECK(distance(corner, Shape::rect(shape.a, shape.b)) == 0.0);
    CHECK(distance(Vec2{1'000'000.0, 0.0}, shape) == 0.0);  // the middle of the side is copper
    // Two such pads corner to corner are farther apart than their boxes.
    const Shape other = Shape::roundRect({1'100'000.0, 600'000.0}, {3'100'000.0, 1'600'000.0}, 250'000.0);
    CHECK(distance(shape, other) > distance(Shape::rect(shape.a, shape.b), Shape::rect(other.a, other.b)));
    // Kept in the file.
    Board board;
    board.footprints.push_back(part);
    const Board back = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    CHECK(back.footprints[0].pads[0].shape == PadShape::RoundRect);
    CHECK(back.footprints[0].pads[0].cornerRatio == 0.25);
}

TEST_CASE("A footprint from the dimensions of its package") {
    // SOIC-8: 3.9 x 4.9 mm body, pads 1.55 x 0.6 mm, 1.27 mm apart, rows 5.4 mm apart.
    PackageSpec spec;
    spec.name = "SOIC-8";
    spec.pads.kind = PadPattern::Kind::TwoRows;
    spec.pads.pins = 8;
    spec.pads.span = fromMm(5.4);
    spec.pads.padLength = fromMm(1.55);
    const Footprint soic = makePackage(spec);
    REQUIRE(soic.pads.size() == 8);
    const auto count = [](const Footprint& footprint, DrawLayer layer, FootprintGraphic::Kind kind) {
        return std::count_if(footprint.graphics.begin(), footprint.graphics.end(), [&](const FootprintGraphic& g) { return g.layer == layer && g.kind == kind; });
    };
    REQUIRE(count(soic, DrawLayer::Courtyard, FootprintGraphic::Kind::Line) == 4);
    REQUIRE(count(soic, DrawLayer::Fabrication, FootprintGraphic::Kind::Line) == 5);  // with the cut corner of pin 1
    REQUIRE(count(soic, DrawLayer::Silkscreen, FootprintGraphic::Kind::Circle) == 1);
    REQUIRE(count(soic, DrawLayer::Silkscreen, FootprintGraphic::Kind::Text) == 1);
    // The pads reach past the body on the left and right: only the top and bottom edge are printed.
    REQUIRE(count(soic, DrawLayer::Silkscreen, FootprintGraphic::Kind::Line) == 2);
    for (const FootprintGraphic& g : soic.graphics) {
        if (g.layer != DrawLayer::Silkscreen || g.kind != FootprintGraphic::Kind::Line) continue;
        for (const Pad& pad : soic.pads) {
            const Shape copper = padShape(soic, pad);
            REQUIRE(distance(Shape::capsule(toVec(g.a), toVec(g.b), static_cast<double>(g.width) / 2), copper) >= static_cast<double>(fromMm(0.2)) - 10);
        }
    }
    // The courtyard holds every pad with its margin, and the dot of pin 1 is above pad 1.
    Coord left = 0, right = 0;
    for (const FootprintGraphic& g : soic.graphics) {
        if (g.layer == DrawLayer::Courtyard) left = std::min({left, g.a.x, g.b.x}), right = std::max({right, g.a.x, g.b.x});
        if (g.layer == DrawLayer::Silkscreen && g.kind == FootprintGraphic::Kind::Circle) {
            REQUIRE(g.a.x == soic.pads[0].offset.x);
            REQUIRE(g.a.y > soic.pads[0].offset.y);
        }
    }
    REQUIRE(right >= fromMm(2.7 + 0.775 + 0.25));
    REQUIRE(left == -right);

    // QFN with a pad under the body: the pads are inside the outline, so the silkscreen keeps to the corners.
    PackageSpec qfn;
    qfn.name = "QFN-16";
    qfn.pads.kind = PadPattern::Kind::FourSides;
    qfn.pads.pins = 16;
    qfn.pads.pitch = fromMm(0.5);
    qfn.pads.span = fromMm(2.9);
    qfn.pads.padLength = fromMm(0.8);
    qfn.pads.padWidth = fromMm(0.25);
    qfn.bodyWidth = qfn.bodyHeight = fromMm(3);
    qfn.thermalWidth = qfn.thermalHeight = fromMm(1.7);
    const Footprint quad = makePackage(qfn);
    REQUIRE(quad.pads.size() == 17);
    REQUIRE(quad.pads.back().name == "17");
    REQUIRE(count(quad, DrawLayer::Silkscreen, FootprintGraphic::Kind::Line) == 8);  // two short lines at each corner
    // Drawing again replaces what was drawn.
    Footprint again = quad;
    dressFootprint(again, qfn.bodyWidth, qfn.bodyHeight);
    REQUIRE(again.graphics.size() == quad.graphics.size());

    // SOT-23-5: two rows of three with place 5 left out - 1, 2, 3 down the left, 4 and 5 at the ends of the right.
    PackageSpec sot;
    sot.pads.kind = PadPattern::Kind::TwoRows;
    sot.pads.pins = 6;
    sot.pads.pitch = fromMm(0.95);
    sot.pads.span = fromMm(2.6);
    sot.pads.skip = {5};
    sot.bodyWidth = fromMm(1.6);
    sot.bodyHeight = fromMm(2.9);
    const Footprint five = makePackage(sot);
    REQUIRE(five.pads.size() == 5);
    REQUIRE(five.pads[3].name == "4");
    REQUIRE(five.pads[3].offset == Point{fromMm(1.3), -fromMm(0.95)});
    REQUIRE(five.pads[4].name == "5");
    REQUIRE(five.pads[4].offset == Point{fromMm(1.3), fromMm(0.95)});
    // A BGA: balls in rows A, B, C... - the row I is left out - and columns 1, 2, 3...; the corner balls may be missing.
    PackageSpec bga;
    bga.pads.kind = PadPattern::Kind::Grid;
    bga.pads.pins = 100;
    bga.pads.columns = 10;
    bga.pads.pitch = fromMm(0.8);
    bga.pads.padWidth = fromMm(0.4);
    bga.pads.skip = {1, 100};
    bga.bodyWidth = bga.bodyHeight = fromMm(9);
    const Footprint balls = makePackage(bga);
    REQUIRE(balls.pads.size() == 98);
    CHECK(balls.pads[0].name == "A2");
    CHECK(balls.pads[0].shape == PadShape::Circle);
    CHECK(balls.pads[0].width == fromMm(0.4));
    CHECK(balls.pads[0].offset == Point{-fromMm(2.8), fromMm(3.6)});
    CHECK(balls.pads[79].name == "J1");   // the ninth row: H, then J
    CHECK(balls.pads.back().name == "K9");
    // SOT-223: three leads on the left, one wide tab in the middle of the right.
    PackageSpec tab;
    tab.pads.kind = PadPattern::Kind::TwoRows;
    tab.pads.pins = 4;
    tab.pads.secondRow = 1;
    tab.pads.secondPadWidth = fromMm(3.3);
    tab.pads.pitch = fromMm(2.3);
    tab.pads.span = fromMm(6.3);
    tab.pads.padLength = fromMm(2);
    tab.pads.padWidth = fromMm(1.5);
    tab.bodyWidth = fromMm(3.5);
    tab.bodyHeight = fromMm(6.5);
    const Footprint sot223 = makePackage(tab);
    REQUIRE(sot223.pads.size() == 4);
    REQUIRE(sot223.pads[1].offset == Point{-fromMm(3.15), 0});
    REQUIRE(sot223.pads[3].offset == Point{fromMm(3.15), 0});
    REQUIRE(sot223.pads[3].height == fromMm(3.3));
    REQUIRE(sot223.pads[0].height == fromMm(1.5));
}

TEST_CASE("A text of several lines, and letters narrower than they are by themselves") {
    const auto box = [](const std::vector<std::pair<Point, Point>>& strokes) {
        Coord x0 = strokes[0].first.x, x1 = x0, y0 = strokes[0].first.y, y1 = y0;
        for (const auto& [a, b] : strokes) {
            for (Point p : {a, b}) x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
        }
        return std::array<Coord, 4>{x0, x1, y0, y1};
    };
    const auto one = box(textStrokes("HH", {0, 0}, fromMm(1)));
    const auto two = box(textStrokes("HH\nHH", {0, 0}, fromMm(1)));
    // Two lines are as wide as one and stand one above the other around the middle.
    REQUIRE(two[0] == one[0]);
    REQUIRE(two[1] == one[1]);
    REQUIRE(two[3] - two[2] > 2 * (one[3] - one[2]));
    REQUIRE(std::abs(two[3] + two[2]) < fromMm(0.01));
    REQUIRE(textWidth("HHHH\nHH", fromMm(1)) == textWidth("HHHH", fromMm(1)));

    FootprintGraphic text;
    text.kind = FootprintGraphic::Kind::Text;
    text.text = "HHHH";
    text.size = fromMm(1);
    PlacedGraphic placed;
    placed.graphic = &text;
    placed.points = {{fromMm(10), fromMm(5)}};
    placed.text = text.text;
    const auto natural = box(placedTextStrokes(placed));
    text.stretch = 0.5;
    const auto narrow = box(placedTextStrokes(placed));
    REQUIRE(std::abs((narrow[1] - narrow[0]) * 2 - (natural[1] - natural[0])) < fromMm(0.01));
    REQUIRE(narrow[3] - narrow[2] == natural[3] - natural[2]);
    REQUIRE(std::abs((narrow[0] + narrow[1]) / 2 - fromMm(10)) < fromMm(0.01));
}

TEST_CASE("Placement uncrosses connections, brings capacitors to supply pins and closes up when the board is tight") {
    // A row of locked parts and as many wired to them, in an order that makes the wires cross.
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    for (int i = 0; i < 5; ++i) {
        Footprint fixed = test::chip("U" + std::to_string(i + 1), 5 + 7 * i, 16);
        fixed.locked = true;
        board.footprints.push_back(fixed);
    }
    for (int i = 0; i < 5; ++i) board.footprints.push_back(test::chip("R" + std::to_string(i + 1), 5 + 7 * i, -8));
    for (int i = 0; i < 5; ++i) {
        const std::string net = "N" + std::to_string(i + 1);
        test::connect(board, net, "R" + std::to_string(i + 1), "1");
        test::connect(board, net, "U" + std::to_string(5 - i), "1");
    }
    const PlaceResult placed = autoPlace(board);
    CHECK(placed.placed == 5);
    CHECK(placed.crossings == 0);
    CHECK(placed.wiresMm < 5 * 6);
    CHECK(placed.channel == fromMm(0.6));

    // Improving never makes it worse, and does the same every time.
    Board plain = board, better = board;
    PlaceOptions all;
    all.onlyOutside = false;
    PlaceOptions first = all;
    first.improve = false;
    const PlaceResult before = autoPlace(plain, first), after = autoPlace(better, all);
    CHECK(after.wiresMm + 3 * after.crossings <= before.wiresMm + 3 * before.crossings + 0.001);
    Board again = board;
    autoPlace(again, all);
    for (std::size_t i = 0; i < again.footprints.size(); ++i) CHECK(again.footprints[i].position == better.footprints[i].position);

    // Ten capacitors between supply and ground, and a chip with two supply pins: five by each pin, none left in the middle.
    Board supply;
    supply.setRectangularOutline(fromMm(60), fromMm(40));
    Footprint chip;
    chip.reference = "U1";
    chip.position = {fromMm(15), fromMm(20)};
    chip.locked = true;
    for (int i = 0; i < 6; ++i) {
        Pad pad;
        pad.name = std::to_string(i + 1);
        pad.width = pad.height = fromMm(1);
        pad.offset = {fromMm(i < 3 ? -5 : 5), fromMm(-4 + 4 * (i % 3))};
        chip.pads.push_back(pad);
    }
    supply.footprints.push_back(chip);
    for (int i = 0; i < 10; ++i) supply.footprints.push_back(test::chip("C" + std::to_string(i + 1), 3 + 5 * i, -8));
    for (const char* pin : {"1", "4"}) test::connect(supply, "+3V3", "U1", pin);
    test::connect(supply, "GND", "U1", "6");
    for (int i = 0; i < 10; ++i) {
        test::connect(supply, "+3V3", "C" + std::to_string(i + 1), "1");
        test::connect(supply, "GND", "C" + std::to_string(i + 1), "2");
    }
    CHECK(autoPlace(supply).placed == 10);
    int left = 0, right = 0;
    for (int i = 0; i < 10; ++i) {
        const Point at = supply.footprints[static_cast<std::size_t>(i) + 1].position;
        CHECK(std::hypot(toMm(at.x) - 15, toMm(at.y) - 20) < 16);
        (at.x < fromMm(15) ? left : right)++;
    }
    CHECK(left >= 3);
    CHECK(right >= 3);

    // Room for all only when they stand closer than asked.
    Board tight;
    tight.setRectangularOutline(fromMm(12), fromMm(8));
    for (int i = 0; i < 40; ++i) tight.footprints.push_back(test::chip("R" + std::to_string(i + 1), 3 * i, -8));
    Board loose = tight;
    PlaceOptions wide;
    wide.tighten = false;
    const PlaceResult asked = autoPlace(loose, wide), closer = autoPlace(tight);
    CHECK(asked.placed < 40);
    CHECK(closer.placed > asked.placed);
    CHECK(closer.channel < fromMm(0.6));
    for (const Footprint& footprint : tight.footprints) {
        const bool out = std::find(closer.noRoom.begin(), closer.noRoom.end(), footprint.reference) != closer.noRoom.end();
        CHECK((footprint.position.y < 0) == out);   // what found no room waits where it was
    }
}

TEST_CASE("Parts waiting outside the board are placed near what they are wired to") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    // A part that stands, and six that wait below the board; R1..R3 are wired to U1, R4..R6 to one another only.
    Footprint anchor = test::chip("U1", 10, 15);
    anchor.locked = true;
    board.footprints.push_back(anchor);
    for (int i = 0; i < 6; ++i) board.footprints.push_back(test::chip("R" + std::to_string(i + 1), 3 + 4 * i, -8));
    test::connect(board, "A", "U1", "1");
    test::connect(board, "A", "R1", "1");
    test::connect(board, "B", "U1", "2");
    test::connect(board, "B", "R2", "1");
    test::connect(board, "C", "R1", "2");
    test::connect(board, "C", "R3", "1");
    test::connect(board, "D", "R4", "1");
    test::connect(board, "D", "R5", "1");
    test::connect(board, "E", "R5", "2");
    test::connect(board, "E", "R6", "1");

    const PlaceResult placed = autoPlace(board);
    REQUIRE(placed.placed == 6);
    REQUIRE(placed.noRoom.empty());
    REQUIRE(board.footprints[0].position == Point{fromMm(10), fromMm(15)});  // the locked part stayed
    // All on the board, none in the room of another, a channel between any two.
    for (std::size_t i = 0; i < board.footprints.size(); ++i) {
        const PadBox a = padBounds(board.footprints[i]);
        REQUIRE(a.left > 0);
        REQUIRE(a.right < fromMm(40));
        REQUIRE(a.bottom > 0);
        REQUIRE(a.top < fromMm(30));
        for (std::size_t j = i + 1; j < board.footprints.size(); ++j) {
            const PadBox b = padBounds(board.footprints[j]);
            const bool apart = a.right + fromMm(0.6) <= b.left || b.right + fromMm(0.6) <= a.left || a.top + fromMm(0.6) <= b.bottom || b.top + fromMm(0.6) <= a.bottom;
            INFO(board.footprints[i].reference << " and " << board.footprints[j].reference);
            REQUIRE(apart);
        }
    }
    // What is wired to U1 stands by it.
    const auto away = [&](const char* a, const char* b) {
        const Point p = board.footprints[board.findFootprint(a)].position, q = board.footprints[board.findFootprint(b)].position;
        return std::hypot(static_cast<double>(p.x - q.x), static_cast<double>(p.y - q.y)) / 1e6;
    };
    REQUIRE(away("R1", "U1") < 6);
    REQUIRE(away("R2", "U1") < 6);
    REQUIRE(away("R3", "R1") < 6);
    REQUIRE(away("R4", "R5") < 6);
    REQUIRE(away("R5", "R6") < 6);
    // Asked again, nothing waits outside: nothing moves.
    const Board before = board;
    REQUIRE(autoPlace(board).placed == 0);
    REQUIRE(board.footprints[3].position == before.footprints[3].position);

    // A board too small: what does not fit stays where it was and is named.
    Board small;
    small.setRectangularOutline(fromMm(4), fromMm(3));
    small.footprints = {test::chip("R1", 1, -5), test::chip("R2", 3, -5)};
    const PlaceResult tight = autoPlace(small);
    REQUIRE(tight.placed + static_cast<int>(tight.noRoom.size()) == 2);
    REQUIRE(!tight.noRoom.empty());
    // With the other side allowed, the part that found no room on top stands on the bottom.
    Board twoSided;
    twoSided.setRectangularOutline(fromMm(4), fromMm(3));
    twoSided.footprints = {test::chip("R1", 1, -5), test::chip("R2", 3, -5)};
    PlaceOptions both;
    both.bothSides = true;
    const PlaceResult under = autoPlace(twoSided, both);
    REQUIRE(under.placed == 2);
    REQUIRE(under.flipped == static_cast<int>(tight.noRoom.size()));
    REQUIRE((twoSided.footprints[0].side == Side::Back) != (twoSided.footprints[1].side == Side::Back));

    // A long part on a narrow board fits only when it may be turned.
    Board narrow;
    narrow.setRectangularOutline(fromMm(3), fromMm(12));
    narrow.footprints = {test::chip("R1", 1, -5)};
    narrow.footprints[0].pads[0].offset.x = -fromMm(2);
    narrow.footprints[0].pads[1].offset.x = fromMm(2);
    REQUIRE(autoPlace(narrow).placed == 0);
    PlaceOptions turning;
    turning.rotate = true;
    const PlaceResult upright = autoPlace(narrow, turning);
    REQUIRE(upright.placed == 1);
    REQUIRE(upright.turned == 1);
    REQUIRE(narrow.footprints[0].rotation == 90.0);

    // Connectors wired to nothing yet go to the edges of the board, one to each, not to its middle.
    Board edges;
    edges.setRectangularOutline(fromMm(30), fromMm(20));
    edges.footprints = {test::chip("J1", 5, -5), test::chip("J2", 10, -5), test::chip("R1", 15, -5)};
    for (int j = 0; j < 2; ++j) {
        for (Pad& pad : edges.footprints[static_cast<std::size_t>(j)].pads) pad.type = PadType::ThroughHole;
    }
    REQUIRE(autoPlace(edges).placed == 3);
    REQUIRE(edges.footprints[0].position.y < fromMm(3));
    REQUIRE(edges.footprints[1].position.y > fromMm(17));
    REQUIRE(std::abs(edges.footprints[2].position.y - fromMm(10)) < fromMm(2));
}

TEST_CASE("An enclosure with a lid and an opening in a wall") {
    MechPart box;
    box.name = "enclosure";
    box.sizeX = fromMm(40);
    box.sizeY = fromMm(30);
    box.sizeZ = fromMm(20);
    box.wall = fromMm(2);
    REQUIRE(partBoxes(box).size() == 5);  // the floor and four walls
    box.lid = true;
    REQUIRE(partBoxes(box).size() == 6);
    // An opening for a connector in the near wall, 10 x 6 mm, its middle 8 mm above the base.
    box.openings.push_back({"near", fromMm(5), fromMm(8), fromMm(10), fromMm(6)});
    const std::vector<Box3> boxes = partBoxes(box);
    REQUIRE(boxes.size() == 9);  // the near wall is four pieces around its opening
    const auto solidAt = [&](double x, double y, double z) {
        for (const Box3& b : boxes) {
            if (std::abs(x - b.centre.x) <= b.half.x && std::abs(y - b.centre.y) <= b.half.y && std::abs(z - b.centre.z) <= b.half.z) return true;
        }
        return false;
    };
    REQUIRE_FALSE(solidAt(5, -14, 8));   // in the opening
    REQUIRE(solidAt(-10, -14, 8));       // the wall beside it
    REQUIRE(solidAt(5, -14, 15));        // and above it
    REQUIRE(solidAt(0, 0, 21));          // the lid
    REQUIRE_FALSE(solidAt(0, 0, 10));    // the room inside
    // A square hole for a cable in the lid: the lid is four pieces around it.
    box.openings.push_back({"lid", 0, 0, fromMm(8), fromMm(8)});
    REQUIRE(partBoxes(box).size() == 12);
    // A round hole for a jack, 8 mm across, in the far wall: the circle is clear all round, and the wall
    // stands close outside it (steps of at most 0.25 mm).
    MechPart::Opening jack{"far", fromMm(-8), fromMm(10), fromMm(8), fromMm(8)};
    jack.round = true;
    box.openings.push_back(jack);
    const std::vector<Box3> withJack = partBoxes(box);
    const auto solidThere = [&](double x, double y, double z) {
        for (const Box3& b : withJack) {
            if (std::abs(x - b.centre.x) <= b.half.x + 1e-9 && std::abs(y - b.centre.y) <= b.half.y + 1e-9 && std::abs(z - b.centre.z) <= b.half.z + 1e-9) return true;
        }
        return false;
    };
    for (int step = 0; step < 72; ++step) {
        const double angle = step * 3.14159265358979323846 / 36;
        for (const double r : {0.0, 2.0, 3.9}) REQUIRE_FALSE(solidThere(-8 + r * std::cos(angle), 14, 10 + r * std::sin(angle)));
        // Outside the circle by more than a step: wall, except near the left and right ends of the circle, where
        // a strip is as wide as the circle is at its middle (an ellipse strip covers its widest point).
        if (std::abs(std::sin(angle)) > 0.2) REQUIRE(solidThere(-8 + 4.6 * std::cos(angle), 14, 10 + 4.6 * std::sin(angle)));
    }
    REQUIRE(solidThere(-8 - 4.3, 14, 10 - 4.3));   // the corners of the square around the circle are wall

    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.parts.push_back(box);
    const std::string path = (std::filesystem::temp_directory_path() / "ctrlboard-lid.ctrlboard").string();
    ctrlboard::io::saveBoard(board, path);
    const Board read = ctrlboard::io::loadBoard(path);
    REQUIRE(read.parts[0].lid);
    REQUIRE(read.parts[0].openings == box.openings);
    REQUIRE(read.parts[0].openings.back().round);

    // Which enclosure a part is in: the one round it, else the first.
    MechPart other = box;
    other.name = "second";
    other.position = {fromMm(100), 0};
    board.parts.push_back(other);
    Footprint inside;
    inside.reference = "J1";
    inside.position = {fromMm(100), fromMm(2)};
    REQUIRE(enclosureOf(board, inside) == 1);
    inside.position = {fromMm(2), fromMm(2)};
    REQUIRE(enclosureOf(board, inside) == 0);
    inside.position = {fromMm(300), 0};
    REQUIRE(enclosureOf(board, inside) == 0);
    REQUIRE(enclosureOf(Board{}, inside) == -1);
}

TEST_CASE("A text that begins or ends at its place, and one written mirrored") {
    const auto extent = [](const FootprintGraphic& text, bool back = false) {
        PlacedGraphic placed;
        placed.graphic = &text;
        placed.back = back;
        placed.points = {text.a};
        placed.rotation = text.rotation;
        placed.text = text.text;
        const auto strokes = placedTextStrokes(placed);
        Coord low = strokes[0].first.x, high = low;
        for (const auto& [from, to] : strokes) low = std::min({low, from.x, to.x}), high = std::max({high, from.x, to.x});
        return std::pair<Coord, Coord>{low, high};
    };
    FootprintGraphic text;
    text.kind = FootprintGraphic::Kind::Text;
    text.text = "FLR";
    text.a = {fromMm(10), fromMm(5)};
    text.size = fromMm(1);
    const auto [midLow, midHigh] = extent(text);
    REQUIRE(std::abs((midLow + midHigh) / 2 - fromMm(10)) < fromMm(0.2));
    text.align = -1;
    REQUIRE(extent(text).first == fromMm(10));
    REQUIRE(extent(text).second - extent(text).first == midHigh - midLow);
    text.align = 1;
    REQUIRE(extent(text).second == fromMm(10));
    // Mirrored, the letter F stands at the other end; a text that begins at its place then runs to the left.
    text.align = -1;
    text.mirrored = true;
    REQUIRE(extent(text).second == fromMm(10));
    // On the back a mirrored text is written as on the front.
    REQUIRE(extent(text, true).first == fromMm(10));
    // It all comes back from the file.
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(10));
    board.drawings.push_back(text);
    const std::string path = (std::filesystem::temp_directory_path() / "ctrlboard-text-align.ctrlboard").string();
    ctrlboard::io::saveBoard(board, path);
    const Board read = ctrlboard::io::loadBoard(path);
    REQUIRE(read.drawings[0].align == -1);
    REQUIRE(read.drawings[0].mirrored);

    // Up and down: around its place, standing on it or hanging under it, by half the height of the letters.
    const auto upDown = [](const FootprintGraphic& words) {
        PlacedGraphic placed;
        placed.graphic = &words;
        placed.points = {words.a};
        placed.rotation = words.rotation;
        placed.text = words.text;
        const auto strokes = placedTextStrokes(placed);
        Coord low = strokes[0].first.y, high = low;
        for (const auto& [from, to] : strokes) low = std::min({low, from.y, to.y}), high = std::max({high, from.y, to.y});
        return std::pair<Coord, Coord>{low, high};
    };
    FootprintGraphic tall;
    tall.kind = FootprintGraphic::Kind::Text;
    tall.text = "HEX";
    tall.a = {fromMm(10), fromMm(5)};
    tall.size = fromMm(2);
    const auto [low0, high0] = upDown(tall);
    REQUIRE(std::abs((low0 + high0) / 2 - fromMm(5)) < fromMm(0.1));
    tall.valign = -1;
    REQUIRE(upDown(tall).first == low0 + fromMm(1));
    REQUIRE(std::abs(upDown(tall).first - fromMm(5)) < fromMm(0.1));  // capitals stand on the line through the place
    tall.valign = 1;
    REQUIRE(upDown(tall).second == high0 - fromMm(1));
    REQUIRE(std::abs(upDown(tall).second - fromMm(5)) < fromMm(0.1));
    // Left to right it stays where it was, and it comes back from the file.
    tall.align = 0;
    board.drawings.push_back(tall);
    ctrlboard::io::saveBoard(board, path);
    REQUIRE(ctrlboard::io::loadBoard(path).drawings[1].valign == 1);
    REQUIRE(ctrlboard::io::loadBoard(path).drawings[0].valign == 0);
}

TEST_CASE("An arc is one drawing: on a footprint it turns and flips with it, on the board it lies as drawn") {
    FootprintGraphic arc;
    arc.kind = FootprintGraphic::Kind::Arc;
    arc.layer = DrawLayer::Silkscreen;
    arc.width = fromMm(0.12);
    arc.a = {fromMm(-1), 0};
    arc.b = {fromMm(1), 0};
    arc.radius = arcBow(arc.a, arc.b, {0, fromMm(1)});  // half a circle over the middle
    REQUIRE(arcMiddle(arc.a, arc.b, arc.radius) == Point{0, fromMm(1)});
    Point centre;
    Coord radius = 0;
    REQUIRE(arcCentre(arc, centre, radius));
    REQUIRE(centre == Point{0, 0});
    REQUIRE(radius == fromMm(1));
    REQUIRE(graphicPath(arc).front() == arc.a);
    REQUIRE(graphicPath(arc).back() == arc.b);
    // A flat one: less than half a circle, its centre far below the line.
    FootprintGraphic flat = arc;
    flat.a = {0, 0};
    flat.b = {fromMm(8), 0};
    flat.radius = fromMm(2);
    REQUIRE(arcCentre(flat, centre, radius));
    REQUIRE(radius == fromMm(5));  // (4² + 2²) / (2·2)
    REQUIRE(centre == Point{fromMm(4), arcMiddle(flat.a, flat.b, flat.radius).y > 0 ? fromMm(-3) : fromMm(3)});
    FootprintGraphic line = arc;
    line.kind = FootprintGraphic::Kind::Line;
    REQUIRE(graphicPath(line).size() == 2);
    REQUIRE_FALSE(arcCentre(line, centre, radius));

    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    Footprint part = test::chip("R1", 10, 10);
    part.graphics = {arc};
    board.footprints = {part};
    const auto placedArc = [&] {
        for (const PlacedGraphic& placed : placedGraphics(board)) {
            if (placed.graphic->kind == FootprintGraphic::Kind::Arc) return placed.points;
        }
        return std::vector<Point>{};
    };
    const auto passes = [](const std::vector<Point>& path, double x, double y) {
        return std::any_of(path.begin(), path.end(), [&](Point p) { return std::hypot(toMm(p.x) - x, toMm(p.y) - y) < 0.01; });
    };
    const auto round = [](const std::vector<Point>& path, double x, double y) {
        return !path.empty() && std::all_of(path.begin(), path.end(), [&](Point p) { return std::abs(std::hypot(toMm(p.x) - x, toMm(p.y) - y) - 1.0) < 0.001; });
    };
    REQUIRE(placedArc().size() > 8);
    REQUIRE(round(placedArc(), 10, 10));
    REQUIRE(passes(placedArc(), 10, 11));
    // A quarter turn counter-clockwise: the top of the arc points to the left.
    board.footprints[0].rotation = 90;
    REQUIRE(round(placedArc(), 10, 10));
    REQUIRE(passes(placedArc(), 9, 10));
    REQUIRE_FALSE(passes(placedArc(), 11, 10));
    // On the back the footprint is mirrored left to right: the arc still bows upwards.
    board.footprints[0].rotation = 0;
    board.footprints[0].side = Side::Back;
    REQUIRE(round(placedArc(), 10, 10));
    REQUIRE(passes(placedArc(), 10, 11));
    REQUIRE_FALSE(passes(placedArc(), 10, 9));

    // On the board itself; kept in the file as one drawing.
    FootprintGraphic own = flat;
    own.layer = DrawLayer::Drawings;
    board.drawings = {own};
    const Board loaded = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    REQUIRE(loaded.drawings.size() == 1);
    REQUIRE(loaded.drawings[0].kind == FootprintGraphic::Kind::Arc);
    REQUIRE(loaded.drawings[0].a == own.a);
    REQUIRE(loaded.drawings[0].b == own.b);
    REQUIRE(loaded.drawings[0].radius == own.radius);
    REQUIRE(loaded.footprints[0].graphics[0].kind == FootprintGraphic::Kind::Arc);
    REQUIRE(loaded.footprints[0].graphics[0].radius == arc.radius);
    // A panel of two keeps it an arc in every copy.
    PanelOptions options;
    options.columns = 2;
    options.rows = 1;
    Board panel;
    makePanel(board, options, panel);
    REQUIRE(std::count_if(panel.drawings.begin(), panel.drawings.end(), [](const FootprintGraphic& g) { return g.kind == FootprintGraphic::Kind::Arc; }) == 2);
}

TEST_CASE("A dimension on a layer follows the footprint and the outline corner it holds on to") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 10, 5), test::chip("R2", 20, 5)};
    const Point pad1 = padPosition(board.footprints[0], board.footprints[0].pads[0]);  // 9.2, 5
    const auto number = [&](int group) {
        for (const FootprintGraphic& drawing : board.drawings) {
            if (drawing.group == group && drawing.kind == FootprintGraphic::Kind::Text) return drawing.text;
        }
        return std::string("none");
    };

    // What a point lies on.
    REQUIRE(dimensionEndAt(board, pad1).footprint == "R1");
    REQUIRE(dimensionEndAt(board, pad1).at == pad1);
    REQUIRE(dimensionEndAt(board, {fromMm(10), fromMm(5)}).footprint == "R1");  // the middle of the footprint
    REQUIRE(dimensionEndAt(board, {0, 0}).outline == 0);
    REQUIRE_FALSE(dimensionEndAt(board, {fromMm(15), fromMm(15)}).held());

    // From the corner of the board to the pad of R1.
    REQUIRE(addLayerDimension(board, {0, 0}, pad1, fromMm(-3), DrawLayer::Drawings, false) == 8);
    REQUIRE(board.layerDimensions.size() == 1);
    const int group = board.layerDimensions[0].group;
    REQUIRE(group > 0);
    REQUIRE(number(group) == "10.47");  // hypot(9.2, 5)
    REQUIRE(refreshLayerDimensions(board) == 0);  // nothing has moved
    REQUIRE(board.drawings.size() == 8);

    // The footprint moves: the number and the lines follow, in the same places of the list.
    board.footprints[0].position.x += fromMm(3);
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(board.drawings.size() == 8);
    REQUIRE(number(group) == "13.18");  // hypot(12.2, 5)
    REQUIRE(refreshLayerDimensions(board) == 0);

    // Turned by a quarter and put on the back: the end stays on its pad.
    board.footprints[0].rotation = 90;
    board.footprints[0].side = Side::Back;
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(board.layerDimensions[0].b.at == padPosition(board.footprints[0], board.footprints[0].pads[0]));

    // The corner of the outline moves.
    board.footprints[0].rotation = 0;
    board.footprints[0].side = Side::Front;
    board.outline[0] = {fromMm(-2), 0};
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(board.layerDimensions[0].a.at == Point{fromMm(-2), 0});
    REQUIRE(number(group) == "15.05");  // hypot(14.2, 5)

    // Moved as a whole: the ends stay, the line lies further away.
    const Coord before = board.layerDimensions[0].offset;
    for (FootprintGraphic& drawing : board.drawings) {
        drawing.a.y -= fromMm(2);
        drawing.b.y -= fromMm(2);
    }
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(board.layerDimensions[0].offset != before);
    REQUIRE(board.layerDimensions[0].a.at == Point{fromMm(-2), 0});
    REQUIRE(number(group) == "15.05");
    REQUIRE(refreshLayerDimensions(board) == 0);

    // The footprint gets another name where it stands: still held. Kept in the file.
    board.footprints[0].reference = "R7";
    REQUIRE(refreshLayerDimensions(board) == 0);
    REQUIRE(board.layerDimensions[0].b.footprint == "R7");
    Board loaded = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    REQUIRE(loaded.layerDimensions.size() == 1);
    REQUIRE(loaded.layerDimensions[0].b.footprint == "R7");
    REQUIRE(loaded.layerDimensions[0].a.outline == 0);
    REQUIRE(refreshLayerDimensions(loaded) == 0);
    loaded.footprints[0].position.y += fromMm(1);
    REQUIRE(refreshLayerDimensions(loaded) == 1);
    REQUIRE(ctrlboard::io::writeBoard(Board{}).find("layer_dimensions") == std::string::npos);

    // The footprint is gone: that end stays where it was; the other still follows.
    const Point last = board.layerDimensions[0].b.at;
    board.footprints.erase(board.footprints.begin());
    refreshLayerDimensions(board);
    REQUIRE(board.layerDimensions.size() == 1);
    REQUIRE_FALSE(board.layerDimensions[0].b.held());
    REQUIRE(board.layerDimensions[0].b.at == last);

    // One of its lines deleted: plain drawings from now on, and they are left as they are.
    board.drawings.erase(board.drawings.begin());
    REQUIRE(refreshLayerDimensions(board) == 0);
    REQUIRE(board.layerDimensions.empty());
    REQUIRE(board.drawings.size() == 7);

    // Between two free points nothing is kept; neither when it is not to follow.
    REQUIRE(addLayerDimension(board, {fromMm(15), fromMm(15)}, {fromMm(18), fromMm(15)}, fromMm(2), DrawLayer::Drawings, false) == 8);
    REQUIRE(addLayerDimension(board, {fromMm(-2), 0}, {fromMm(30), 0}, fromMm(2), DrawLayer::Drawings, false, fromMm(1), false) == 8);
    REQUIRE(board.layerDimensions.empty());
    REQUIRE(addLayerDimension(board, {0, 0}, {0, 0}, fromMm(2), DrawLayer::Drawings, false) == 0);

    // Two dimensions: one deleted whole, the other goes on following.
    REQUIRE(addLayerDimension(board, {fromMm(30), 0}, {fromMm(30), fromMm(20)}, fromMm(-2), DrawLayer::Drawings, false) == 8);
    REQUIRE(addLayerDimension(board, {fromMm(30), fromMm(20)}, {0, fromMm(20)}, fromMm(-2), DrawLayer::Drawings, false) == 8);
    REQUIRE(board.layerDimensions.size() == 2);
    const int first = board.layerDimensions[0].group, second = board.layerDimensions[1].group;
    std::erase_if(board.drawings, [&](const FootprintGraphic& drawing) { return drawing.group == first; });
    board.outline[2] = {fromMm(30), fromMm(25)};
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(board.layerDimensions.size() == 1);
    REQUIRE(board.layerDimensions[0].group == second);
    REQUIRE(number(second) == "30.41");  // hypot(30, 5)
}

TEST_CASE("A dimension on a layer holds on to a via and follows it when it is moved") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int net = board.addNet("GND");
    board.vias.push_back(Via{net, {fromMm(10), fromMm(5)}, fromMm(0.6), fromMm(0.3)});
    board.vias.push_back(Via{net, {fromMm(20), fromMm(5)}, fromMm(0.6), fromMm(0.3)});
    // Anywhere on the copper of the via: the end is its centre.
    const DimensionEnd onVia = dimensionEndAt(board, {fromMm(10.2), fromMm(5)});
    REQUIRE(onVia.held());
    REQUIRE(onVia.viaIndex == 0);
    REQUIRE(onVia.at == Point{fromMm(10), fromMm(5)});
    REQUIRE(addLayerDimension(board, {0, 0}, {fromMm(10), fromMm(5)}, fromMm(-3), DrawLayer::Drawings, false) == 8);
    REQUIRE(board.vias[0].id == 1);
    REQUIRE(board.vias[1].id == 0);  // a number only for a via something holds on to
    REQUIRE(board.layerDimensions.size() == 1);
    REQUIRE(board.layerDimensions[0].b.via == 1);
    // A second dimension on the other via gets the next number.
    REQUIRE(addLayerDimension(board, {fromMm(30), 0}, {fromMm(20), fromMm(5)}, fromMm(3), DrawLayer::Drawings, false) == 8);
    REQUIRE(board.vias[1].id == 2);
    const auto numberOf = [&](int group) {
        for (const FootprintGraphic& drawing : board.drawings) {
            if (drawing.group == group && drawing.kind == FootprintGraphic::Kind::Text) return drawing.text;
        }
        return std::string("none");
    };
    const int first = board.layerDimensions[0].group;
    REQUIRE(numberOf(first) == "11.18");  // hypot(10, 5)
    // The vias change places in the list and the first is moved: the dimension finds it by its number.
    std::swap(board.vias[0], board.vias[1]);
    board.vias[1].position = {fromMm(12), fromMm(5)};
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(numberOf(first) == "13.00");  // hypot(12, 5)
    // Kept in the file: the via's number and what the end holds on to.
    const std::string path = (std::filesystem::temp_directory_path() / "ctrlboard_via_dimension.ctrlboard").string();
    ctrlboard::io::saveBoard(board, path);
    Board read = ctrlboard::io::loadBoard(path);
    std::filesystem::remove(path);
    REQUIRE(read.layerDimensions.size() == 2);
    REQUIRE(read.layerDimensions[0].b.via == 1);
    REQUIRE(read.vias[1].id == 1);
    read.vias[1].position = {fromMm(12), fromMm(9)};
    REQUIRE(refreshLayerDimensions(read) == 1);
    // A deleted via (ripped up by the router): the end stays where it was and waits for a via there.
    const Via gone = read.vias[1];
    read.vias.erase(read.vias.begin() + 1);
    refreshLayerDimensions(read);
    REQUIRE(read.layerDimensions.size() == 2);
    REQUIRE(read.layerDimensions[0].b.at == Point{fromMm(12), fromMm(9)});
    // Laid anew in the same place, as a new via without a number: it is taken and followed.
    Via again = gone;
    again.id = 0;
    read.vias.push_back(again);
    refreshLayerDimensions(read);
    REQUIRE(read.vias.back().id > 0);
    REQUIRE(read.layerDimensions[0].b.via == read.vias.back().id);
    read.vias.back().position = {fromMm(12), fromMm(10)};
    REQUIRE(refreshLayerDimensions(read) == 1);
    REQUIRE(read.layerDimensions[0].b.at == Point{fromMm(12), fromMm(10)});
}

TEST_CASE("A dimension on a layer holds on to a track and follows it when the track is moved") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int net = board.addNet("SIG");
    board.tracks.push_back({net, 0, {fromMm(5), fromMm(10)}, {fromMm(15), fromMm(10)}, fromMm(0.3)});
    board.tracks.push_back({net, 0, {fromMm(15), fromMm(10)}, {fromMm(15), fromMm(18)}, fromMm(0.3)});
    // On the copper of the first track, 4 mm along it: the end is on its middle line there.
    const DimensionEnd onTrack = dimensionEndAt(board, {fromMm(9), fromMm(10.1)});
    REQUIRE(onTrack.held());
    REQUIRE(onTrack.trackIndex == 0);
    REQUIRE(onTrack.along == Catch::Approx(0.4));
    REQUIRE(onTrack.at == Point{fromMm(9), fromMm(10)});
    REQUIRE(addLayerDimension(board, {0, fromMm(10)}, {fromMm(9), fromMm(10)}, fromMm(-3), DrawLayer::Drawings, false) == 8);
    REQUIRE(board.tracks[0].id == 1);
    REQUIRE(board.tracks[1].id == 0);
    REQUIRE(board.layerDimensions[0].b.track == 1);
    const int group = board.layerDimensions[0].group;
    const auto number = [&](const Board& b) {
        for (const FootprintGraphic& drawing : b.drawings) {
            if (drawing.group == group && drawing.kind == FootprintGraphic::Kind::Text) return drawing.text;
        }
        return std::string("none");
    };
    REQUIRE(number(board) == "9.00");
    // The track is moved 2 mm to the right and stretched: the end keeps its share of the way.
    board.tracks[0].a.x += fromMm(2);
    board.tracks[0].b.x += fromMm(4);
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(number(board) == "11.80");   // 7 + 0.4 * 12
    // Kept in the file.
    const Board read = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    REQUIRE(read.tracks[0].id == 1);
    REQUIRE(read.layerDimensions[0].b.track == 1);
    REQUIRE(read.layerDimensions[0].b.along == Catch::Approx(0.4));
    // Deleted (ripped up), the end stays where it was and waits; a track laid anew through it is taken.
    board.tracks.erase(board.tracks.begin());
    refreshLayerDimensions(board);
    REQUIRE(board.layerDimensions[0].b.at == Point{fromMm(11.8), fromMm(10)});
    board.tracks.push_back({net, 0, {fromMm(6), fromMm(10)}, {fromMm(16), fromMm(10)}, fromMm(0.3)});
    refreshLayerDimensions(board);
    REQUIRE(board.tracks.back().id > 0);
    REQUIRE(board.layerDimensions[0].b.track == board.tracks.back().id);
    REQUIRE(board.layerDimensions[0].b.along == Catch::Approx(0.58));
    board.tracks.back().a.y = board.tracks.back().b.y = fromMm(12);
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(board.layerDimensions[0].b.at == Point{fromMm(11.8), fromMm(12)});
}

TEST_CASE("A dimension on a layer holds on to drawings of the board and of footprints") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(40));
    const auto draw = [&](FootprintGraphic::Kind kind, Point a, Point b, Coord radius) {
        FootprintGraphic graphic;
        graphic.kind = kind;
        graphic.a = a;
        graphic.b = b;
        graphic.radius = radius;
        graphic.width = fromMm(0.2);
        board.drawings.push_back(graphic);
    };
    draw(FootprintGraphic::Kind::Line, {fromMm(10), fromMm(5)}, {fromMm(10), fromMm(15)}, 0);
    draw(FootprintGraphic::Kind::Circle, {fromMm(30), fromMm(10)}, {}, fromMm(4));
    draw(FootprintGraphic::Kind::Arc, {fromMm(40), fromMm(10)}, {fromMm(50), fromMm(10)}, fromMm(3));
    FootprintGraphic shape;
    shape.kind = FootprintGraphic::Kind::Polygon;
    shape.width = fromMm(0.2);
    shape.points = {{fromMm(10), fromMm(20)}, {fromMm(20), fromMm(20)}, {fromMm(20), fromMm(30)}, {fromMm(10), fromMm(30)}};
    board.drawings.push_back(shape);
    // On the stroke of the line; the middle and the edge of the circle; the top of the arc; a side of the polygon.
    const DimensionEnd line = dimensionEndAt(board, {fromMm(10.05), fromMm(10)});
    CHECK(line.drawingIndex == 0);
    CHECK(line.at == Point{fromMm(10), fromMm(10)});
    CHECK(dimensionEndAt(board, {fromMm(30), fromMm(10)}).side == 0);
    CHECK(dimensionEndAt(board, {fromMm(30), fromMm(10)}).drawingIndex == 1);
    CHECK(dimensionEndAt(board, {fromMm(26), fromMm(10)}).at == Point{fromMm(26), fromMm(10)});
    const Point top = arcMiddle(board.drawings[2].a, board.drawings[2].b, board.drawings[2].radius);
    CHECK(dimensionEndAt(board, top).drawingIndex == 2);
    CHECK(std::abs(dimensionEndAt(board, top).along - 0.5) < 0.01);
    CHECK(dimensionEndAt(board, {fromMm(20), fromMm(25)}).side == 1);
    CHECK_FALSE(dimensionEndAt(board, {fromMm(12), fromMm(10)}).held());
    // From the line to the near edge of the circle: 16 mm; the circle is moved and made larger.
    REQUIRE(addLayerDimension(board, {fromMm(10), fromMm(10)}, {fromMm(26), fromMm(10)}, fromMm(-3), DrawLayer::Drawings, false) > 0);
    REQUIRE(board.layerDimensions.size() == 1);
    CHECK(board.drawings[0].id == 1);
    CHECK(board.drawings[1].id == 2);
    // Another dimension does not hold on to the strokes of this one.
    CHECK_FALSE(dimensionEndAt(board, board.drawings.back().a).held());
    board.drawings[1].a.x += fromMm(5);
    board.drawings[1].radius = fromMm(5);
    CHECK(refreshLayerDimensions(board) == 1);
    CHECK(board.layerDimensions[0].b.at == Point{fromMm(30), fromMm(10)});
    CHECK(board.drawings.back().text == "20.00");
    // Kept in the file.
    Board read = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    REQUIRE(read.layerDimensions.size() == 1);
    CHECK(read.layerDimensions[0].b.drawing == 2);
    CHECK(read.layerDimensions[0].b.side == 1);
    read.drawings[0].a.x = read.drawings[0].b.x = fromMm(8);
    CHECK(refreshLayerDimensions(read) == 1);
    CHECK(read.layerDimensions[0].a.at == Point{fromMm(8), fromMm(10)});
    // The line deleted: that end lets go and stays where it was.
    read.drawings.erase(read.drawings.begin());
    refreshLayerDimensions(read);
    REQUIRE(read.layerDimensions.size() == 1);
    CHECK_FALSE(read.layerDimensions[0].a.held());
    CHECK(read.layerDimensions[0].a.at == Point{fromMm(8), fromMm(10)});
    // On the silkscreen of a footprint: the end goes with the footprint, on the back mirrored too.
    Board parts;
    parts.footprints = {test::chip("R1", 20, 20)};
    FootprintGraphic silk;
    silk.a = {fromMm(3), fromMm(-2)};
    silk.b = {fromMm(3), fromMm(2)};
    silk.width = fromMm(0.15);
    parts.footprints[0].graphics.push_back(silk);
    const DimensionEnd onSilk = dimensionEndAt(parts, {fromMm(23), fromMm(21)});
    CHECK(onSilk.footprint == "R1");
    CHECK(onSilk.local == Point{fromMm(3), fromMm(1)});
    parts.footprints[0].side = Side::Back;
    CHECK(dimensionEndAt(parts, {fromMm(17), fromMm(21)}).footprint == "R1");
}

TEST_CASE("A dimension turned or mirrored as a whole keeps holding on to its ends") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    board.footprints = {test::chip("R1", 10, 10), test::chip("R2", 20, 10)};
    REQUIRE(addLayerDimension(board, board.footprints[0].position, board.footprints[1].position, fromMm(3), DrawLayer::Drawings, false) > 0);
    const int group = board.layerDimensions[0].group;
    const auto own = [&] {
        std::vector<FootprintGraphic*> found;
        for (FootprintGraphic& drawing : board.drawings) {
            if (drawing.group == group) found.push_back(&drawing);
        }
        return found;
    };
    const auto turnAll = [&](Point about, bool mirror) {
        for (FootprintGraphic* drawing : own()) {
            for (Point* p : {&drawing->a, &drawing->b}) {
                const Coord x = p->x - about.x, y = p->y - about.y;
                *p = mirror ? Point{about.x + x, about.y - y} : Point{about.x - y, about.y + x};
            }
        }
    };
    // Turned a quarter about the middle of R1: the drawings come back between R1 and R2 at the distance the line now has.
    turnAll(board.footprints[0].position, false);
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(board.layerDimensions.size() == 1);
    REQUIRE(board.layerDimensions[0].a.footprint == "R1");
    REQUIRE(board.layerDimensions[0].b.footprint == "R2");
    REQUIRE(board.layerDimensions[0].a.at == board.footprints[0].position);
    // Mirrored top to bottom about R1: the line goes to the other side of the measured way.
    const Coord before = board.layerDimensions[0].offset;
    turnAll(board.footprints[0].position, true);
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(board.layerDimensions.size() == 1);
    REQUIRE(board.layerDimensions[0].b.footprint == "R2");
    REQUIRE((board.layerDimensions[0].offset > 0) != (before > 0));
    // Turned with the footprints it measures (a group turned as a whole): it still measures them.
    for (Footprint& footprint : board.footprints) {
        const Coord x = footprint.position.x - fromMm(15), y = footprint.position.y - fromMm(10);
        footprint.position = {fromMm(15) - y, fromMm(10) + x};
    }
    turnAll({fromMm(15), fromMm(10)}, false);
    refreshLayerDimensions(board);
    REQUIRE(board.layerDimensions.size() == 1);
    REQUIRE(board.layerDimensions[0].a.at == board.footprints[0].position);
    REQUIRE(board.layerDimensions[0].b.at == board.footprints[1].position);
    // One line moved alone is no longer a dimension: plain drawings.
    own()[0]->b.x += fromMm(1);
    refreshLayerDimensions(board);
    REQUIRE(board.layerDimensions.empty());
}

TEST_CASE("A dimension holds on to a corner of a cutout and keeps it when the ring gets another corner") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.cutouts.push_back({{fromMm(10), fromMm(8)}, {fromMm(14), fromMm(8)}, {fromMm(14), fromMm(12)}, {fromMm(10), fromMm(12)}});
    const DimensionEnd corner = dimensionEndAt(board, {fromMm(14), fromMm(8)});
    REQUIRE(corner.cutout == 0);
    REQUIRE(corner.outline == 1);
    REQUIRE(corner.corners == 4);
    REQUIRE(corner.held());
    REQUIRE(dimensionEndAt(board, {0, 0}).cutout == -1);
    REQUIRE(dimensionEndAt(board, {0, 0}).corners == 4);
    // From the corner of the board to the corner of the cutout: 14 mm along, 8 up.
    REQUIRE(addLayerDimension(board, {0, 0}, {fromMm(14), fromMm(8)}, fromMm(-3), DrawLayer::Drawings, false) == 8);
    REQUIRE(board.layerDimensions.size() == 1);
    const auto number = [&] {
        for (const FootprintGraphic& drawing : board.drawings) {
            if (drawing.kind == FootprintGraphic::Kind::Text) return drawing.text;
        }
        return std::string("none");
    };
    REQUIRE(number() == "16.12");
    // The corner of the cutout moves: the dimension follows.
    board.cutouts[0][1] = {fromMm(16), fromMm(8)};
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(number() == "17.89");  // hypot(16, 8)
    // Kept in the file with its cutout.
    Board loaded = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    REQUIRE(loaded.layerDimensions[0].b.cutout == 0);
    REQUIRE(loaded.layerDimensions[0].b.outline == 1);
    REQUIRE(loaded.layerDimensions[0].b.corners == 4);
    REQUIRE(loaded.layerDimensions[0].a.corners == 4);
    REQUIRE(refreshLayerDimensions(loaded) == 0);
    // A corner put into the ring before it: the corner held on to has another number and is still followed.
    board.cutouts[0].insert(board.cutouts[0].begin() + 1, Point{fromMm(12), fromMm(7)});
    REQUIRE(refreshLayerDimensions(board) == 0);
    REQUIRE(board.layerDimensions[0].b.outline == 2);
    REQUIRE(board.layerDimensions[0].b.corners == 5);
    board.cutouts[0][2] = {fromMm(18), fromMm(8)};
    REQUIRE(refreshLayerDimensions(board) == 1);
    REQUIRE(number() == "19.70");  // hypot(18, 8)
    // The same with the outline of the board: a corner before the one held on to.
    board.outline.insert(board.outline.begin(), Point{fromMm(-1), fromMm(5)});
    REQUIRE(refreshLayerDimensions(board) == 0);
    REQUIRE(board.layerDimensions[0].a.outline == 1);
    REQUIRE(board.layerDimensions[0].a.held());
    // The corner taken out of the ring: that end stays where it was, the other goes on following.
    board.cutouts[0].erase(board.cutouts[0].begin() + 2);
    refreshLayerDimensions(board);
    REQUIRE(board.layerDimensions.size() == 1);
    REQUIRE_FALSE(board.layerDimensions[0].b.held());
    REQUIRE(board.layerDimensions[0].b.at == Point{fromMm(18), fromMm(8)});
    REQUIRE(number() == "19.70");
    // The cutout gone altogether leaves a dimension between a corner of the board and a free point.
    board.cutouts.clear();
    REQUIRE(refreshLayerDimensions(board) == 0);
    REQUIRE(board.layerDimensions.size() == 1);
}

TEST_CASE("A route is put into a group by hand, up to its pads and branches") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(40));
    board.footprints = {test::chip("R1", 10, 10), test::chip("R2", 20, 10), test::chip("R3", 40, 30)};
    const int net = board.addNet("A");
    const int other = board.addNet("B");
    for (Footprint& footprint : board.footprints) footprint.pads[1].net = net, footprint.pads[0].net = net;
    const auto track = [&](int onNet, int layer, double ax, double ay, double bx, double by) {
        board.tracks.push_back({onNet, layer, {fromMm(ax), fromMm(ay)}, {fromMm(bx), fromMm(by)}, fromMm(0.2)});
    };
    track(net, 0, 20.8, 10, 25, 10);    // 0: from the pad of R2
    track(net, 1, 25, 10, 30, 20);      // 1: on the back, through the via
    track(net, 1, 30, 20, 39.2, 30);    // 2: on to the pad of R3
    track(net, 1, 30, 20, 30, 25);      // 3: a branch
    track(other, 0, 25, 10, 25, 5);     // 4: another net meets the via's place
    board.vias.push_back({net, {fromMm(25), fromMm(10)}, fromMm(0.6), fromMm(0.3)});

    Board::Route route = board.routeOf(0);
    REQUIRE(route.tracks == std::vector<std::size_t>{0, 1});  // ends at the branch
    REQUIRE(route.vias == std::vector<std::size_t>{0});
    REQUIRE(board.routeOf(1).tracks == std::vector<std::size_t>{0, 1});
    REQUIRE(board.routeOf(4).tracks == std::vector<std::size_t>{4});
    REQUIRE(board.routeOf(99).tracks.empty());
    // Without the branch it goes on up to the pad of R3, and not through it.
    board.tracks.erase(board.tracks.begin() + 3);
    track(net, 1, 39.2, 30, 45, 30);   // 4: from the pad of R3 on
    route = board.routeOf(0);
    REQUIRE(route.tracks == std::vector<std::size_t>{0, 1, 2});
    // Into the group of R1 and R2, then moved with it; a teardrop is left alone.
    const int group = board.freeGroup();
    board.footprints[0].group = board.footprints[1].group = group;
    REQUIRE(board.setCopperGroup(route.tracks, route.vias, group) == 4);
    REQUIRE(board.setCopperGroup(route.tracks, route.vias, group) == 0);
    REQUIRE(board.tracks[4].group == 0);
    board.moveGroup(group, {fromMm(1), 0});
    REQUIRE(board.tracks[2].b == Point{fromMm(40.2), fromMm(30)});
    REQUIRE(board.vias[0].position == Point{fromMm(26), fromMm(10)});
    REQUIRE(board.setCopperGroup({0, 1, 2}, {0}, 0) == 4);
    board.tracks[0].teardrop = true;
    REQUIRE(board.setCopperGroup({0}, {}, group) == 0);
    // Without the via the back track does not join the front one.
    board.tracks[0].teardrop = false;
    board.vias.clear();
    REQUIRE(board.routeOf(0).tracks == std::vector<std::size_t>{0});
}

TEST_CASE("The tracks and vias between the footprints of a group join it and move with it") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(40));
    board.footprints = {test::chip("R1", 10, 10), test::chip("R2", 20, 10), test::chip("R3", 40, 30)};
    const int net = board.addNet("A");
    board.tracks.push_back({net, 0, {fromMm(10.8), fromMm(10)}, {fromMm(19.2), fromMm(10)}, fromMm(0.2)});  // between R1 and R2
    board.tracks.push_back({net, 0, {fromMm(19.2), fromMm(10)}, {fromMm(40), fromMm(30)}, fromMm(0.2)});     // leaves towards R3
    board.tracks.push_back({net, 0, {fromMm(12), fromMm(10)}, {fromMm(15), fromMm(10)}, fromMm(0.2), false, true});  // between them, locked
    board.vias.push_back({net, {fromMm(15), fromMm(10)}, fromMm(0.6), fromMm(0.3)});
    board.vias.push_back({net, {fromMm(40), fromMm(30)}, fromMm(0.6), fromMm(0.3)});
    REQUIRE(board.groupCopper(0) == 0);
    REQUIRE(board.groupCopper(7) == 0);  // no footprint of that group
    const int group = board.freeGroup();
    board.footprints[0].group = board.footprints[1].group = group;
    REQUIRE(board.groupCopper(group) == 3);  // two tracks and a via
    REQUIRE(board.tracks[0].group == group);
    REQUIRE(board.tracks[1].group == 0);     // one end outside the box
    REQUIRE(board.tracks[2].group == group);
    REQUIRE(board.vias[0].group == group);
    REQUIRE(board.vias[1].group == 0);
    REQUIRE(board.groupCopper(group) == 0);  // nothing new
    REQUIRE(board.freeGroup() == group + 1);
    // A second group does not take what the first has.
    board.footprints[2].group = group + 1;
    REQUIRE(board.groupCopper(group + 1) == 1);  // the via on R3
    REQUIRE(board.vias[1].group == group + 1);

    // Kept in the file.
    const Board loaded = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    REQUIRE(loaded.tracks[0].group == group);
    REQUIRE(loaded.tracks[1].group == 0);
    REQUIRE(loaded.vias[0].group == group);
    REQUIRE(loaded.vias[1].group == group + 1);

    // Moved as a whole; what is locked and what is of no group stays.
    const Board before = board;
    REQUIRE(board.moveGroup(group, {fromMm(2), fromMm(-3)}) == 4);  // two footprints, a track and a via
    REQUIRE(board.footprints[0].position == Point{fromMm(12), fromMm(7)});
    REQUIRE(board.footprints[1].position == Point{fromMm(22), fromMm(7)});
    REQUIRE(board.footprints[2].position == before.footprints[2].position);
    REQUIRE(board.tracks[0].a == Point{fromMm(12.8), fromMm(7)});
    REQUIRE(board.tracks[0].b == Point{fromMm(21.2), fromMm(7)});
    REQUIRE(board.tracks[1].a == before.tracks[1].a);
    REQUIRE(board.tracks[2].a == before.tracks[2].a);  // locked
    REQUIRE(board.vias[0].position == Point{fromMm(17), fromMm(7)});
    REQUIRE(board.vias[1].position == before.vias[1].position);
    REQUIRE(board.moveGroup(group, {0, 0}) == 0);
    REQUIRE(board.moveGroup(0, {fromMm(1), 0}) == 0);

    // Turned as one block around R1: R2 goes round it, the track and the via with them; four turns bring all back.
    {
        Board turning = board;
        const Board start = turning;
        const Point pivot = turning.footprints[0].position;  // 12, 7
        REQUIRE(turning.rotateGroup(group, pivot) == 4);
        REQUIRE(turning.footprints[0].position == pivot);
        REQUIRE(turning.footprints[0].rotation == 90);
        REQUIRE(turning.footprints[1].position == Point{fromMm(12), fromMm(17)});  // 10 mm to the right became 10 mm up
        REQUIRE(turning.tracks[0].a == Point{fromMm(12), fromMm(7.8)});
        REQUIRE(turning.tracks[0].b == Point{fromMm(12), fromMm(16.2)});
        REQUIRE(turning.vias[0].position == Point{fromMm(12), fromMm(12)});
        REQUIRE(turning.tracks[2].a == start.tracks[2].a);  // locked
        REQUIRE(turning.footprints[2].position == start.footprints[2].position);
        // The pads are where the track ends: the block is still joined.
        REQUIRE(padPosition(turning.footprints[0], turning.footprints[0].pads[1]) == turning.tracks[0].a);
        REQUIRE(padPosition(turning.footprints[1], turning.footprints[1].pads[0]) == turning.tracks[0].b);
        for (int i = 0; i < 3; ++i) turning.rotateGroup(group, pivot);
        REQUIRE(turning.footprints[1].position == start.footprints[1].position);
        REQUIRE(turning.footprints[1].rotation == start.footprints[1].rotation);
        REQUIRE(turning.tracks[0].a == start.tracks[0].a);
        REQUIRE(turning.vias[0].position == start.vias[0].position);
        // A locked footprint holds the whole group.
        turning.footprints[1].locked = true;
        REQUIRE(turning.rotateGroup(group, pivot) == 0);
        REQUIRE(turning.footprints[0].rotation == start.footprints[0].rotation);
        REQUIRE(turning.rotateGroup(0, pivot) == 0);
    }

    // Put on the other side as one block, mirrored about R1: R2 lands on its other side, and the track
    // still ends on the pads it joined. Also from a turned block; twice brings all back.
    for (int turns : {0, 1}) {
        Board flipping = board;
        const Point pivot = flipping.footprints[0].position;
        for (int i = 0; i < turns; ++i) flipping.rotateGroup(group, pivot);
        const Board start = flipping;
        REQUIRE(padPosition(start.footprints[0], start.footprints[0].pads[1]) == start.tracks[0].a);
        REQUIRE(flipping.flipGroup(group, pivot) == 4);
        REQUIRE(flipping.footprints[0].position == pivot);
        REQUIRE(flipping.footprints[0].side == Side::Back);
        REQUIRE(flipping.footprints[1].side == Side::Back);
        REQUIRE(flipping.footprints[1].position == Point{2 * pivot.x - start.footprints[1].position.x, start.footprints[1].position.y});
        REQUIRE(flipping.tracks[0].layer == flipping.copperLayers - 1);
        REQUIRE(flipping.tracks[0].a == Point{2 * pivot.x - start.tracks[0].a.x, start.tracks[0].a.y});
        REQUIRE(flipping.vias[0].position == Point{2 * pivot.x - start.vias[0].position.x, start.vias[0].position.y});
        REQUIRE(padPosition(flipping.footprints[0], flipping.footprints[0].pads[1]) == flipping.tracks[0].a);
        REQUIRE(padPosition(flipping.footprints[1], flipping.footprints[1].pads[0]) == flipping.tracks[0].b);
        REQUIRE(flipping.tracks[2].layer == start.tracks[2].layer);  // locked
        REQUIRE(flipping.footprints[2].side == Side::Front);
        REQUIRE(flipping.flipGroup(group, pivot) == 4);
        REQUIRE(flipping.footprints[1].position == start.footprints[1].position);
        REQUIRE(flipping.footprints[1].rotation == start.footprints[1].rotation);
        REQUIRE(flipping.footprints[1].side == Side::Front);
        REQUIRE(flipping.tracks[0].a == start.tracks[0].a);
        REQUIRE(flipping.tracks[0].layer == start.tracks[0].layer);
        flipping.footprints[0].locked = true;
        REQUIRE(flipping.flipGroup(group, pivot) == 0);
    }

    // Taken apart, its copper is free again.
    REQUIRE(board.ungroupCopper(group) == 3);
    REQUIRE(board.tracks[0].group == 0);
    REQUIRE(board.vias[0].group == 0);
    REQUIRE(board.vias[1].group == group + 1);
    REQUIRE(board.ungroupCopper(group) == 0);
}

TEST_CASE("The build of a board: copper and dielectric layers that add up to its thickness") {
    // Two layers: the core is what the copper leaves.
    const std::vector<Board::StackLayer> two = defaultStackup(2, fromMm(1.6));
    REQUIRE(two.size() == 3);
    REQUIRE(two[0].copper);
    REQUIRE(two[0].name == "F.Cu");
    REQUIRE(two[0].thickness == 35'000);
    REQUIRE_FALSE(two[1].copper);
    REQUIRE(two[1].thickness == fromMm(1.6) - 70'000);
    REQUIRE(two[1].epsilon == 4.5);
    REQUIRE(two[2].name == "B.Cu");
    REQUIRE(stackupProblem(two, 2).empty());
    // Four and six layers: a thin prepreg under each outer layer, cores between; the sum is the thickness.
    for (int layers : {4, 6, 8}) {
        const std::vector<Board::StackLayer> stack = defaultStackup(layers, fromMm(1.6));
        REQUIRE(stack.size() == static_cast<std::size_t>(2 * layers - 1));
        Coord sum = 0;
        for (const Board::StackLayer& layer : stack) sum += layer.thickness;
        REQUIRE(sum == fromMm(1.6));
        REQUIRE(stack[1].name == "prepreg");
        REQUIRE(stack[1].thickness == fromMm(0.2));
        REQUIRE(stack[stack.size() - 2].thickness == fromMm(0.2));
        REQUIRE(stack[3].name == "core");
        REQUIRE(stack[2].name == "In1.Cu");
        REQUIRE(stackupProblem(stack, layers).empty());
    }
    // One layer of copper lies on its base.
    const std::vector<Board::StackLayer> one = defaultStackup(1, fromMm(1.0));
    REQUIRE(one.size() == 2);
    REQUIRE(one[0].copper);
    REQUIRE(one[1].thickness == fromMm(1.0) - 35'000);
    REQUIRE(stackupProblem(one, 1).empty());
    REQUIRE_FALSE(stackupProblem(two, 1).empty());
    REQUIRE_FALSE(stackupProblem(one, 2).empty());
    {
        Board single;
        single.copperLayers = 1;
        REQUIRE(trackSurround(single, 0).height == 0);   // no plane to count against
        REQUIRE(trackSurround(single, 0).copper == 35'000);
    }
    // What cannot be taken.
    REQUIRE_FALSE(stackupProblem({}, 2).empty());
    REQUIRE_FALSE(stackupProblem(two, 4).empty());
    std::vector<Board::StackLayer> wrong = two;
    wrong[1].epsilon = 0.5;
    REQUIRE_FALSE(stackupProblem(wrong, 2).empty());
    wrong = two;
    wrong[1].thickness = 0;
    REQUIRE_FALSE(stackupProblem(wrong, 2).empty());
    wrong = two;
    wrong.pop_back();
    REQUIRE_FALSE(stackupProblem(wrong, 2).empty());
    wrong = two;
    wrong[1].copper = true;
    REQUIRE_FALSE(stackupProblem(wrong, 2).empty());

    // A board without a build of its own has the usual one; a track on an outer layer sees the dielectric under it.
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    REQUIRE(board.stackup.empty());
    REQUIRE(stackupOf(board) == defaultStackup(4, fromMm(1.6)));
    TrackSurround outer = trackSurround(board, 0);
    REQUIRE_FALSE(outer.stripline);
    REQUIRE(outer.height == fromMm(0.2));
    REQUIRE(outer.copper == 35'000);
    REQUIRE(outer.epsilon == 4.5);
    REQUIRE(trackSurround(board, 3).height == fromMm(0.2));
    // An inner layer lies between the copper above and below it.
    const TrackSurround inner = trackSurround(board, 1);
    REQUIRE(inner.stripline);
    const Coord core = fromMm(1.6) - 4 * 35'000 - 2 * fromMm(0.2);
    REQUIRE(inner.height == fromMm(0.2) + 35'000 + core);
    REQUIRE(inner.nearer == fromMm(0.2));
    REQUIRE(outer.nearer == 0);
    REQUIRE(inner.epsilon == 4.5);
    REQUIRE(trackSurround(board, 7).height == 0);

    // A build of its own: the thickness of the board follows, and it is kept in the file.
    std::vector<Board::StackLayer> own = defaultStackup(4, fromMm(1.6));
    own[1] = {false, "2116", fromMm(0.11), 4.2};
    own[3].epsilon = 4.6;
    setStackup(board, own);
    REQUIRE(board.stackup == own);
    REQUIRE(board.thickness == fromMm(1.6) - fromMm(0.09));
    REQUIRE(trackSurround(board, 0).height == fromMm(0.11));
    REQUIRE(trackSurround(board, 0).epsilon == 4.2);
    // Between a thin layer of 4.2 and a thick core of 4.6 the permittivity is nearer the core's.
    const double mixed = trackSurround(board, 1).epsilon;
    REQUIRE(mixed > 4.5);
    REQUIRE(mixed < 4.6);
    const Board loaded = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    REQUIRE(loaded.stackup == own);
    REQUIRE(loaded.thickness == board.thickness);
    REQUIRE(ctrlboard::io::writeBoard(Board{}).find("stackup") == std::string::npos);
    {
        // A file whose thickness disagrees with its layers: the layers decide.
        std::string text = ctrlboard::io::writeBoard(board);
        const std::string was = "\"thickness\":" + std::to_string(board.thickness);
        const std::size_t at = text.find(was);
        if (at != std::string::npos) {
            text.replace(at, was.size(), "\"thickness\":999000");
            REQUIRE(ctrlboard::io::readBoard(text).thickness == board.thickness);
        }
    }
    // One that does not fit is refused and the board keeps what it had; an empty one goes back to the usual build.
    REQUIRE_THROWS_AS(setStackup(board, two), std::invalid_argument);
    REQUIRE(board.stackup == own);
    setStackup(board, {});
    REQUIRE(board.stackup.empty());
    REQUIRE(stackupOf(board) == defaultStackup(4, board.thickness));
    // A build left over from another number of layers is not used.
    board.stackup = two;
    REQUIRE(stackupOf(board) == defaultStackup(4, board.thickness));
}

TEST_CASE("A via joins the whole board or only some of its layers") {
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int net = board.addNet("SIG"), other = board.addNet("OTHER");
    Via through{net, {fromMm(5), fromMm(5)}, fromMm(0.6), fromMm(0.3)};
    REQUIRE(viaIsThrough(board, through));
    REQUIRE(viaFirstLayer(board, through) == 0);
    REQUIRE(viaLastLayer(board, through) == 3);
    Via blind = through;
    setViaLayers(board, blind, 1, 0);   // either order
    REQUIRE_FALSE(viaIsThrough(board, blind));
    REQUIRE(viaFirstLayer(board, blind) == 0);
    REQUIRE(viaLastLayer(board, blind) == 1);
    REQUIRE(viaOnLayer(board, blind, 1));
    REQUIRE_FALSE(viaOnLayer(board, blind, 2));
    setViaLayers(board, blind, 0, 3);   // the whole board is a through via again
    REQUIRE(viaIsThrough(board, blind));
    REQUIRE(blind.to == -1);
    REQUIRE_THROWS_AS(setViaLayers(board, blind, 1, 1), std::invalid_argument);
    REQUIRE_THROWS_AS(setViaLayers(board, blind, 0, 4), std::invalid_argument);
    REQUIRE_THROWS_AS(setViaLayers(board, blind, -1, 2), std::invalid_argument);
    // Layers left over from a board with more of them: the via counts as through.
    Via stale = through;
    stale.from = 1;
    stale.to = 5;
    REQUIRE(viaIsThrough(board, stale));

    // A blind via from the front to In1 joins tracks on those two layers and not one on the back.
    setViaLayers(board, blind, 0, 1);
    board.vias.push_back(blind);
    board.tracks.push_back({net, 0, {fromMm(1), fromMm(5)}, {fromMm(5), fromMm(5)}, fromMm(0.2)});
    board.tracks.push_back({net, 1, {fromMm(5), fromMm(5)}, {fromMm(9), fromMm(5)}, fromMm(0.2)});
    board.tracks.push_back({net, 3, {fromMm(5), fromMm(5)}, {fromMm(5), fromMm(9)}, fromMm(0.2)});
    const Connectivity joined = findConnectivity(board);
    const auto groupOf = [&](CopperItem::Kind kind, int index) {
        for (std::size_t i = 0; i < joined.items.size(); ++i) {
            if (joined.items[i].kind == kind && joined.items[i].index == index) return joined.group[i];
        }
        return -1;
    };
    REQUIRE(groupOf(CopperItem::Kind::Track, 0) == groupOf(CopperItem::Kind::Via, 0));
    REQUIRE(groupOf(CopperItem::Kind::Track, 1) == groupOf(CopperItem::Kind::Via, 0));
    REQUIRE(groupOf(CopperItem::Kind::Track, 2) != groupOf(CopperItem::Kind::Via, 0));
    // Two spans that meet, and two that do not.
    CopperItem top, bottom, whole, single;
    top.layer = bottom.layer = whole.layer = -1;
    top.firstLayer = 0, top.lastLayer = 1;
    bottom.firstLayer = 2, bottom.lastLayer = 3;
    single.layer = 2;
    REQUIRE_FALSE(top.sharesLayer(bottom));
    REQUIRE(top.sharesLayer(whole));
    REQUIRE(whole.sharesLayer(bottom));
    REQUIRE(bottom.sharesLayer(single));
    REQUIRE(single.sharesLayer(bottom));
    REQUIRE_FALSE(single.sharesLayer(top));
    REQUIRE_FALSE(top.onLayer(2));
    bottom.firstLayer = 1;
    REQUIRE(top.sharesLayer(bottom));

    // Kept in the file by the names of its layers; a through via says nothing.
    board.vias.push_back(through);
    board.vias.back().position = {fromMm(20), fromMm(10)};
    const std::string text = ctrlboard::io::writeBoard(board);
    REQUIRE(text.find("\"layers\"") != std::string::npos);
    {
        Board plain = board;
        plain.vias.erase(plain.vias.begin());
        REQUIRE(ctrlboard::io::writeBoard(plain).find("\"layers\"") == std::string::npos);
    }
    const Board loaded = ctrlboard::io::readBoard(text);
    REQUIRE(loaded.vias.size() == 2);
    REQUIRE(viaFirstLayer(loaded, loaded.vias[0]) == 0);
    REQUIRE(viaLastLayer(loaded, loaded.vias[0]) == 1);
    REQUIRE(viaIsThrough(loaded, loaded.vias[1]));
    REQUIRE(ctrlboard::io::writeBoard(loaded) == text);

    // A group turned to the other side takes its blind via along: front..In1 becomes In2..back.
    Board flipped = board;
    flipped.footprints.push_back(ctrlboard::core::Footprint{});
    flipped.footprints[0].reference = "U1";
    flipped.footprints[0].position = {fromMm(5), fromMm(5)};
    flipped.footprints[0].group = 7;
    flipped.vias[0].group = 7;
    REQUIRE(flipped.flipGroup(7, {fromMm(15), fromMm(10)}) > 0);
    REQUIRE(viaFirstLayer(flipped, flipped.vias[0]) == 2);
    REQUIRE(viaLastLayer(flipped, flipped.vias[0]) == 3);
    (void)other;
}

TEST_CASE("A panel of a board to be broken off tabs with mouse bites") {
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(10));
    board.footprints = {test::chip("R1", 5, 5), test::chip("R2", 15, 5)};
    board.cutouts.push_back({{fromMm(1), fromMm(8)}, {fromMm(2), fromMm(8)}, {fromMm(2), fromMm(9)}});
    PanelOptions options;
    options.columns = 3;
    options.rows = 2;
    options.parting = PanelOptions::Parting::Tabs;
    options.gap = fromMm(2);
    Board panel;
    const PanelResult made = makePanel(board, options, panel);
    INFO(made.reason);
    REQUIRE(made.done);
    REQUIRE(made.width == fromMm(78));   // frame 5 + 3 boards of 20 + 4 slots of 2 + frame 5
    REQUIRE(made.height == fromMm(36));  // frame 5 + 2 boards of 10 + 3 slots of 2 + frame 5
    REQUIRE(panel.footprints[10].position == Point{fromMm(56), fromMm(24)});  // R1 of the last copy
    // One tab on each edge: 9 across the rows of slot, 8 across the columns; 7 holes of 0.5 mm in 5 mm.
    REQUIRE(made.tabs == 17);
    REQUIRE(made.bites == 24 * 7);  // a row of holes for every board edge a tab joins
    // No V-cuts.
    REQUIRE(std::none_of(panel.drawings.begin(), panel.drawings.end(), [](const FootprintGraphic& g) { return g.text == "V-CUT"; }));
    // The slots: the 6 cut-outs of the copies and 12 crosses; inside the panel, clear of every board,
    // and as much as the lattice of slots less the tabs.
    REQUIRE(panel.cutouts.size() == 6 + 12);
    const auto onBoard = [&](double x, double y) {
        for (int row = 0; row < 2; ++row) {
            for (int column = 0; column < 3; ++column) {
                const double left = 7 + column * 22, low = 7 + row * 12;
                if (x > left + 1e-9 && x < left + 20 - 1e-9 && y > low + 1e-9 && y < low + 10 - 1e-9) return true;
            }
        }
        return false;
    };
    double area = 0;
    for (std::size_t c = 6; c < panel.cutouts.size(); ++c) {
        const std::vector<Point>& slot = panel.cutouts[c];
        REQUIRE(slot.size() >= 4);
        double twice = 0;
        for (std::size_t k = 0; k < slot.size(); ++k) {
            const Point p = slot[k], q = slot[(k + 1) % slot.size()];
            REQUIRE((p.x == q.x || p.y == q.y));
            REQUIRE(p.x > fromMm(5) - 1);
            REQUIRE(p.x < fromMm(73) + 1);
            REQUIRE(p.y > fromMm(5) - 1);
            REQUIRE(p.y < fromMm(31) + 1);
            // The middle of every side is in the slot, on no board.
            REQUIRE_FALSE(onBoard(toMm((p.x + q.x) / 2), toMm((p.y + q.y) / 2)));
            twice += toMm(p.x) * toMm(q.y) - toMm(q.x) * toMm(p.y);
        }
        area += std::abs(twice) / 2;
    }
    REQUIRE(area == Catch::Approx(68.0 * 26 - 6 * 200 - 17 * 5 * 2).margin(1e-6));
    // The holes: on the edges of the boards, no copper.
    int holes = 0;
    for (const Footprint& part : panel.footprints) {
        if (part.reference.rfind("MB", 0) != 0) continue;
        for (const Pad& pad : part.pads) {
            ++holes;
            REQUIRE(pad.type == PadType::Mechanical);
            REQUIRE(pad.drill == fromMm(0.5));
            const Point at = padPosition(part, pad);
            const double x = toMm(at.x), y = toMm(at.y);
            const bool onEdgeX = std::fmod(x - 7 + 22, 22) < 1e-9 || std::abs(std::fmod(x - 7 + 22, 22) - 20) < 1e-9;
            const bool onEdgeY = std::fmod(y - 7 + 12, 12) < 1e-9 || std::abs(std::fmod(y - 7 + 12, 12) - 10) < 1e-9;
            REQUIRE((onEdgeX || onEdgeY));
        }
    }
    REQUIRE(holes == made.bites);
    // Nothing to buy or to place.
    REQUIRE(ctrlboard::io::bomCsv(panel).find("MB1") == std::string::npos);
    REQUIRE(ctrlboard::io::placementCsv(panel).find("MB1") == std::string::npos);
    // Two tabs on an edge: one more piece of slot between them on each edge along the width.
    PanelOptions two = options;
    two.tabsPerEdge = 2;
    two.tabWidth = fromMm(3);
    Board twice;
    REQUIRE(makePanel(board, two, twice).done);
    REQUIRE(twice.cutouts.size() == 6 + 12 + 9 + 8);
    // What does not fit is told and nothing is made.
    for (const auto& change : std::vector<std::function<void(PanelOptions&)>>{
             [](PanelOptions& o) { o.gap = fromMm(0.5); }, [](PanelOptions& o) { o.rail = fromMm(2); },
             [](PanelOptions& o) { o.tabWidth = fromMm(12); }, [](PanelOptions& o) { o.biteSpacing = fromMm(0.4); }}) {
        PanelOptions wrong = options;
        change(wrong);
        REQUIRE_FALSE(makePanel(board, wrong, twice).done);
    }
}

TEST_CASE("Each board of a panel has its pour where the board is") {
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(10));
    const int ground = board.addNet("GND");
    Zone zone;
    zone.net = ground;
    zone.keepIslands = true;
    board.zones.push_back(zone);
    fillZones(board);
    REQUIRE_FALSE(board.zones[0].filled.empty());
    PanelOptions options;
    options.gap = fromMm(2);
    Board panel;
    REQUIRE(makePanel(board, options, panel).done);
    REQUIRE(panel.zones.size() == 4);
    for (const Zone& copy : panel.zones) {
        Coord left = copy.outline[0].x, right = left, low = copy.outline[0].y, high = low;
        for (Point p : copy.outline) left = std::min(left, p.x), right = std::max(right, p.x), low = std::min(low, p.y), high = std::max(high, p.y);
        REQUIRE_FALSE(copy.filled.empty());
        for (const auto& ring : copy.filled) {
            for (Point p : ring) REQUIRE((p.x >= left && p.x <= right && p.y >= low && p.y <= high));
        }
    }
}

TEST_CASE("A board that is not a rectangle is put on a panel with a slot milled along its outline") {
    // A round board (a drone flight controller) and an L: tabs from the box round the board to its edge,
    // the holes of each tab on the edge where their own lines meet it.
    std::vector<Point> circle;
    for (int k = 0; k < 72; ++k) {
        const double a = k * 3.14159265358979323846 / 36;
        circle.push_back({fromMm(15 + 15 * std::cos(a)), fromMm(15 + 15 * std::sin(a))});
    }
    const std::vector<Point> ell{{0, 0}, {fromMm(30), 0}, {fromMm(30), fromMm(10)}, {fromMm(12), fromMm(10)}, {fromMm(12), fromMm(25)}, {0, fromMm(25)}};
    for (const std::vector<Point>& outline : {circle, ell}) {
        Board board;
        board.outline = outline;
        board.footprints = {test::chip("R1", 6, 6)};
        PanelOptions options;
        options.columns = 2;
        options.rows = 2;
        options.parting = PanelOptions::Parting::Tabs;
        options.gap = fromMm(2);
        Board panel;
        const PanelResult made = makePanel(board, options, panel);
        INFO(made.reason);
        REQUIRE(made.done);
        REQUIRE(made.boards == 4);
        REQUIRE(made.tabs >= 4);
        REQUIRE(made.bites >= made.tabs * 7);
        REQUIRE_FALSE(panel.cutouts.empty());
        // Every hole on the edge of a copy, within a hundredth of a millimetre (the edge cut into straight pieces).
        const auto onEdge = [&](Point p) {
            double best = 1e300;
            for (int c = 0; c < 4; ++c) {
                const Coord bx = fromMm(5 + 2) + (c % 2) * (fromMm(30) + fromMm(2)), by = fromMm(5 + 2) + (c / 2) * ((outline == ell ? fromMm(25) : fromMm(30)) + fromMm(2));
                for (std::size_t i = 0; i < outline.size(); ++i) {
                    const Vec2 a = toVec({outline[i].x + bx, outline[i].y + by}), b = toVec({outline[(i + 1) % outline.size()].x + bx, outline[(i + 1) % outline.size()].y + by});
                    best = std::min(best, distance(toVec(p), Shape::capsule(a, b, 0)));
                }
            }
            return best < static_cast<double>(fromMm(0.01));
        };
        int holes = 0;
        for (const Footprint& part : panel.footprints) {
            if (part.reference.rfind("MB", 0) != 0) continue;
            for (const Pad& pad : part.pads) {
                ++holes;
                REQUIRE(onEdge(padPosition(part, pad)));
            }
        }
        REQUIRE(holes == made.bites);
        // The slots never cut a board: no corner of a cut-out lies inside a copy.
        for (const std::vector<Point>& cut : panel.cutouts) {
            for (Point p : cut) {
                for (int c = 0; c < 4; ++c) {
                    const Point by = panel.footprints[static_cast<std::size_t>(c)].position;
                    const Point local{p.x - by.x + fromMm(6), p.y - by.y + fromMm(6)};
                    // inside by more than the arc tolerance
                    if (insidePolygon(toVec(local), outline)) {
                        double edge = 1e300;
                        for (std::size_t i = 0; i < outline.size(); ++i) edge = std::min(edge, distance(toVec(local), Shape::capsule(toVec(outline[i]), toVec(outline[(i + 1) % outline.size()]), 0)));
                        REQUIRE(edge < static_cast<double>(fromMm(0.01)));
                    }
                }
            }
        }
        // V-cuts cannot part it.
        options.parting = PanelOptions::Parting::VCut;
        REQUIRE_FALSE(makePanel(board, options, panel).done);
    }
}

TEST_CASE("A tab is made narrower where copper runs near the edge, before it is put on the copper") {
    // Copper 0.3 mm from the lower edge all along but for a gap 3 mm wide in the middle: a tab of 5 mm does not
    // fit there with its holes clear, one of 2.5 mm does.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.nets.push_back({"GND"});
    board.tracks.push_back({1, 0, {fromMm(0.5), fromMm(0.425)}, {fromMm(13.5), fromMm(0.425)}, fromMm(0.25)});
    board.tracks.push_back({1, 0, {fromMm(16.5), fromMm(0.425)}, {fromMm(29.5), fromMm(0.425)}, fromMm(0.25)});
    PanelOptions options;
    options.columns = 1;
    options.rows = 1;
    options.parting = PanelOptions::Parting::Tabs;
    options.gap = fromMm(2);
    Board panel;
    const PanelResult made = makePanel(board, options, panel);
    INFO(made.reason);
    REQUIRE(made.done);
    CHECK(made.tabsOnCopper == 0);
    CHECK(made.narrowTabs >= 1);
    // Every hole keeps the clearance from the copper.
    for (const Footprint& part : panel.footprints) {
        if (part.reference.rfind("MB", 0) != 0) continue;
        for (const Pad& pad : part.pads) {
            const Vec2 hole = toVec(padPosition(part, pad));
            for (const Track& track : panel.tracks) {
                CHECK(distance(hole, Shape::capsule(toVec(track.a), toVec(track.b), static_cast<double>(track.width) / 2)) >=
                      static_cast<double>(board.rules.holeClearance + options.biteDrill / 2) - 1);
            }
        }
    }
}

TEST_CASE("A panel of a board to be parted along V-cuts") {
    Board board;
    board.name = "small";
    board.setRectangularOutline(fromMm(20), fromMm(10));
    board.footprints = {test::chip("R1", 5, 5), test::chip("R2", 15, 5)};
    test::connect(board, "A", "R1", "2");
    test::connect(board, "A", "R2", "1");
    const int a = board.findNet("A");
    board.tracks.push_back({a, 0, {fromMm(6), fromMm(5)}, {fromMm(14), fromMm(5)}, fromMm(0.25)});
    board.vias.push_back({a, {fromMm(10), fromMm(5)}, fromMm(0.6), fromMm(0.3)});
    Zone pour;
    pour.net = a;
    board.zones.push_back(pour);
    board.cutouts.push_back({{fromMm(1), fromMm(8)}, {fromMm(2), fromMm(8)}, {fromMm(2), fromMm(9)}});
    PanelOptions options;
    options.columns = 3;
    options.rows = 2;
    Board panel;
    const PanelResult made = makePanel(board, options, panel);
    REQUIRE(made.done);
    REQUIRE(made.boards == 6);
    REQUIRE(made.width == fromMm(60));
    REQUIRE(made.height == fromMm(30));  // two boards and two rails of 5 mm
    REQUIRE(panel.footprints.size() == 12);
    REQUIRE(panel.tracks.size() == 6);
    REQUIRE(panel.vias.size() == 6);
    REQUIRE(panel.cutouts.size() == 6);
    REQUIRE(panel.zones.size() == 6);
    REQUIRE(panel.zones[0].outline.size() == 4);  // the pour of each copy keeps to its copy
    // The last copy: third column, second row.
    REQUIRE(panel.footprints[10].position == Point{fromMm(45), fromMm(20)});
    REQUIRE(panel.findNet("A") > 0);
    REQUIRE(panel.findNet("A#6") > 0);
    REQUIRE(panel.footprints[10].pads[1].net == panel.findNet("A#6"));
    REQUIRE(panel.tracks[5].net == panel.findNet("A#6"));
    // V-cuts: between the rows and at both rails, and between the columns; and the word for the maker.
    int across = 0, along = 0, words = 0;
    for (const FootprintGraphic& drawing : panel.drawings) {
        across += drawing.kind == FootprintGraphic::Kind::Line && drawing.a.y == drawing.b.y;
        along += drawing.kind == FootprintGraphic::Kind::Line && drawing.a.x == drawing.b.x;
        words += drawing.text == "V-CUT";
    }
    REQUIRE(across == 3);  // y = 5, 15, 25
    REQUIRE(along == 2);   // x = 20, 40
    REQUIRE(words == 1);
    // For the assembly line: three marks for the cameras and four holes for the pins, all in the rails.
    {
        PanelOptions line = options;
        line.fiducials = true;
        line.toolingHole = fromMm(3);
        Board equipped;
        REQUIRE(makePanel(board, line, equipped).done);
        REQUIRE(equipped.footprints.size() == 12 + 3 + 4);
        int marks = 0, holes = 0;
        for (const Footprint& part : equipped.footprints) {
            const bool mark = part.reference.rfind("FID", 0) == 0, hole = part.reference.rfind("PH", 0) == 0;
            if (!mark && !hole) continue;
            marks += mark, holes += hole;
            // In a rail, clear of its edges.
            const bool lowRail = part.position.y == fromMm(2.5), highRail = part.position.y == fromMm(27.5);
            REQUIRE((lowRail || highRail));
            REQUIRE(part.position.x >= fromMm(5));
            REQUIRE(part.position.x <= fromMm(55));
            REQUIRE(part.pads.size() == 1);
            if (mark) {
                REQUIRE(part.pads[0].type == PadType::Smd);
                REQUIRE(part.pads[0].width == fromMm(1));
                REQUIRE(part.pads[0].noPaste);
                REQUIRE(part.pads[0].maskExpansion == fromMm(0.5));
                REQUIRE(part.side == Side::Front);
            } else {
                REQUIRE(part.pads[0].type == PadType::Mechanical);
                REQUIRE(part.pads[0].drill == fromMm(3));
            }
        }
        REQUIRE(marks == 3);
        REQUIRE(holes == 4);
        // They bring no finding of the rule check with them: the panel has as many as without them.
        REQUIRE(ctrlboard::drc::check(equipped).violations.size() == ctrlboard::drc::check(panel).violations.size());
        // No two of them on each other, and the corner without a mark is the upper right one.
        for (std::size_t i = 12; i < equipped.footprints.size(); ++i) {
            for (std::size_t k = i + 1; k < equipped.footprints.size(); ++k) {
                const Point a = equipped.footprints[i].position, b = equipped.footprints[k].position;
                REQUIRE(std::hypot(static_cast<double>(a.x - b.x), static_cast<double>(a.y - b.y)) >= static_cast<double>(fromMm(4)));
            }
        }
        const auto upperRight = std::count_if(equipped.footprints.begin() + 12, equipped.footprints.end(), [](const Footprint& part) {
            return part.reference.rfind("FID", 0) == 0 && part.position.x > fromMm(30) && part.position.y > fromMm(15);
        });
        REQUIRE(upperRight == 0);
        // Marks on the back too when the board has parts there.
        Board twoSided = board;
        twoSided.footprints[1].side = Side::Back;
        Board both;
        REQUIRE(makePanel(twoSided, line, both).done);
        REQUIRE(std::count_if(both.footprints.begin(), both.footprints.end(), [](const Footprint& part) { return part.reference.rfind("FID", 0) == 0 && part.side == Side::Back; }) == 3);
        // Rails too narrow for them, or a panel too short, are told and nothing is made.
        line.rail = fromMm(4);
        REQUIRE_FALSE(makePanel(board, line, equipped).done);
        line.toolingHole = 0;
        REQUIRE(makePanel(board, line, equipped).done);
        line.rail = fromMm(2);
        REQUIRE_FALSE(makePanel(board, line, equipped).done);
        line.rail = fromMm(5);
        line.columns = 1;  // 20 mm wide
        REQUIRE_FALSE(makePanel(board, line, equipped).done);
        // The marks and the holes are nothing to buy and nothing to place.
        line.columns = 3;
        line.toolingHole = fromMm(3);
        REQUIRE(makePanel(board, line, equipped).done);
        const std::string bom = ctrlboard::io::bomCsv(equipped);
        REQUIRE(bom.find("PH1") == std::string::npos);
        REQUIRE(bom.find("FID1") == std::string::npos);
        REQUIRE(ctrlboard::io::placementCsv(equipped).find("PH1") == std::string::npos);
    }
    // The board itself is as it was, and a board that is no rectangle gives no panel.
    REQUIRE(board.footprints.size() == 2);
    board.outline.push_back({fromMm(10), fromMm(12)});
    REQUIRE_FALSE(makePanel(board, options, panel).done);
}

TEST_CASE("The calculators: width of a track for a current and the impedance of a track") {
    namespace calc = ctrlboard::core::calc;
    // IPC-2221: 1 A with a rise of 10 degrees in 35 um copper needs 0.30 mm outside and 0.78 mm inside.
    REQUIRE(calc::trackWidth(1, 10, 0.035, true) == Catch::Approx(0.300).margin(0.002));
    REQUIRE(calc::trackWidth(1, 10, 0.035, false) == Catch::Approx(0.781).margin(0.002));
    REQUIRE(calc::trackCurrent(calc::trackWidth(2.5, 20, 0.07, true), 20, 0.07, true) == Catch::Approx(2.5));
    // 100 mm of a track 1 mm wide in 35 um copper: 49 milliohms.
    REQUIRE(calc::trackResistance(1, 100, 0.035) == Catch::Approx(0.0491).margin(0.0002));
    // The textbook 50 ohm lines: 3 mm over 1.6 mm of FR-4, 0.35 mm over 0.2 mm of prepreg.
    REQUIRE(calc::microstrip(3.0, 1.6, 0.035, 4.5) == Catch::Approx(50).margin(1.5));
    REQUIRE(calc::microstrip(0.35, 0.2, 0.035, 4.3) == Catch::Approx(50).margin(1.5));
    // A wider track has less impedance, a pair less than twice one track, and a wide gap parts the pair.
    REQUIRE(calc::microstrip(0.5, 0.2, 0.035, 4.3) < calc::microstrip(0.3, 0.2, 0.035, 4.3));
    const double one = calc::microstrip(0.2, 0.2, 0.035, 4.3);
    REQUIRE(calc::differentialMicrostrip(one, 0.2, 0.2) < 2 * one);
    REQUIRE(calc::differentialMicrostrip(one, 5, 0.2) == Catch::Approx(2 * one).margin(0.01));
    REQUIRE(calc::stripline(0.15, 0.4, 0.035, 4.3) == Catch::Approx(50).margin(4));
    // Nearer to one plane: in the middle the same as stripline(), off it less, and the order of the two does not matter.
    const double middle = (0.4 - 0.035) / 2;
    REQUIRE(calc::asymmetricStripline(0.15, middle, middle, 0.035, 4.3) == Catch::Approx(calc::stripline(0.15, 0.4, 0.035, 4.3)).epsilon(0.001));
    REQUIRE(calc::asymmetricStripline(0.15, 0.1, 0.265, 0.035, 4.3) < calc::stripline(0.15, 0.4, 0.035, 4.3));
    REQUIRE(calc::asymmetricStripline(0.15, 0.265, 0.1, 0.035, 4.3) == calc::asymmetricStripline(0.15, 0.1, 0.265, 0.035, 4.3));
    REQUIRE(calc::asymmetricStripline(0.15, 0, 0.3, 0.035, 4.3) == 0);
    REQUIRE(calc::trackWidth(0, 10, 0.035, true) == 0);
    // A via of 0.3 mm with 25 um of plating: a tube of 0.0255 mm2 that carries 1.9 A at 10 degrees
    // and has about a milliohm through a board of 1.6 mm.
    REQUIRE(calc::viaArea(0.3, 0.025) == Catch::Approx(0.02553).margin(0.0001));
    REQUIRE(calc::viaCurrent(0.3, 0.025, 10) == Catch::Approx(1.90).margin(0.03));
    REQUIRE(calc::viaResistance(0.3, 0.025, 1.6) == Catch::Approx(0.00108).margin(0.00002));
    REQUIRE(calc::viaCurrent(0.6, 0.025, 10) > calc::viaCurrent(0.3, 0.025, 10));
    REQUIRE(calc::viaCurrent(0, 0.025, 10) == 0);
}

TEST_CASE("Both tracks of a pair are laid along the line between them") {
    using ctrlboard::core::offsetPair;
    using ctrlboard::core::PairPaths;
    // A straight line to the right: the left track above it (Y up), the right one below.
    PairPaths straight = offsetPair({{0, 0}, {fromMm(5), 0}, {fromMm(5), 0}, {fromMm(10), 0}}, fromMm(0.2));
    REQUIRE(straight.left == std::vector<Point>{{0, fromMm(0.2)}, {fromMm(10), fromMm(0.2)}});
    REQUIRE(straight.right == std::vector<Point>{{0, -fromMm(0.2)}, {fromMm(10), -fromMm(0.2)}});
    // A right-angle turn to the left: the inner (left) track turns earlier, the outer later, both 0.2 from the line.
    PairPaths corner = offsetPair({{0, 0}, {fromMm(10), 0}, {fromMm(10), fromMm(10)}}, fromMm(0.2));
    REQUIRE(corner.left == std::vector<Point>{{0, fromMm(0.2)}, {fromMm(9.8), fromMm(0.2)}, {fromMm(9.8), fromMm(10)}});
    REQUIRE(corner.right == std::vector<Point>{{0, -fromMm(0.2)}, {fromMm(10.2), -fromMm(0.2)}, {fromMm(10.2), fromMm(10)}});
    // A turn of 45 degrees: every piece of both tracks stays parallel to its piece of the line, 0.2 away.
    const std::vector<Point> bent{{0, 0}, {fromMm(10), 0}, {fromMm(15), fromMm(5)}, {fromMm(25), fromMm(5)}};
    const PairPaths both = offsetPair(bent, fromMm(0.2));
    for (const std::vector<Point>* path : {&both.left, &both.right}) {
        REQUIRE(path->size() == 4);
        for (std::size_t i = 1; i < 4; ++i) {
            const double ux = static_cast<double>(bent[i].x - bent[i - 1].x), uy = static_cast<double>(bent[i].y - bent[i - 1].y), length = std::hypot(ux, uy);
            for (const Point& end : {(*path)[i - 1], (*path)[i]}) {
                const double away = std::abs(ux * static_cast<double>(end.y - bent[i].y) - uy * static_cast<double>(end.x - bent[i].x)) / length;
                REQUIRE(away == Catch::Approx(200'000).margin(2));
            }
        }
    }
    // What cannot be: one point, a line turning back, a piece too short for the inner track.
    REQUIRE_THROWS_AS(offsetPair({{0, 0}, {0, 0}}, fromMm(0.2)), std::invalid_argument);
    REQUIRE_THROWS_AS(offsetPair({{0, 0}, {fromMm(5), 0}, {fromMm(2), 0}}, fromMm(0.2)), std::invalid_argument);
    REQUIRE_THROWS_AS(offsetPair({{0, 0}, {fromMm(5), 0}, {fromMm(5), fromMm(0.3)}, {0, fromMm(0.3)}}, fromMm(0.2)), std::invalid_argument);
    REQUIRE_THROWS_AS(offsetPair({{0, 0}, {fromMm(5), 0}}, 0), std::invalid_argument);

    // On a board: the two nets get their tracks, the gap between the edges is the one asked for everywhere.
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    const int p = board.addNet("USB_DP"), n = board.addNet("USB_DM");
    const std::vector<ctrlboard::core::DiffPair> pairs = ctrlboard::core::findDiffPairs(board);
    REQUIRE(pairs.size() == 1);
    REQUIRE(ctrlboard::core::routePairAlong(board, pairs[0], {{fromMm(5), fromMm(5)}, {fromMm(15), fromMm(5)}, {fromMm(20), fromMm(10)}, {fromMm(30), fromMm(10)}}, 0, fromMm(0.15), fromMm(0.2)) == 6);
    REQUIRE(board.tracks.size() == 6);
    REQUIRE(board.tracks[0].net == p);
    REQUIRE(board.tracks[3].net == n);
    REQUIRE(board.tracks[0].a.y > board.tracks[3].a.y);   // the positive one on the left of a line going right: above
    REQUIRE(board.tracks[0].width == fromMm(0.2));
    const ctrlboard::core::DiffPairCoupling coupling = ctrlboard::core::diffPairCoupling(board, pairs[0], fromMm(0.15));
    REQUIRE(coupling.coupled > 20e6);
    REQUIRE(coupling.off == 0);
    board.rules.diffPairGap = fromMm(0.15);
    board.rules.clearance = fromMm(0.15);
    for (const ctrlboard::drc::Violation& violation : ctrlboard::drc::check(board).violations) {
        REQUIRE(violation.type != "diff_pair_gap");
        REQUIRE(violation.type != "clearance");
    }
    // The other way round, and what is refused.
    Board mirrored;
    mirrored.setRectangularOutline(fromMm(40), fromMm(20));
    mirrored.addNet("USB_DP");
    mirrored.addNet("USB_DM");
    ctrlboard::core::routePairAlong(mirrored, pairs[0], {{fromMm(5), fromMm(5)}, {fromMm(15), fromMm(5)}}, 0, fromMm(0.15), fromMm(0.2), false);
    REQUIRE(mirrored.tracks[0].a.y < mirrored.tracks[1].a.y);
    REQUIRE_THROWS_AS(ctrlboard::core::routePairAlong(mirrored, pairs[0], {{0, 0}, {fromMm(5), 0}}, 5, fromMm(0.15), fromMm(0.2)), std::invalid_argument);
    REQUIRE_THROWS_AS(ctrlboard::core::routePairAlong(mirrored, pairs[0], {{0, 0}, {fromMm(5), 0}}, 0, 0, fromMm(0.2)), std::invalid_argument);
    REQUIRE(mirrored.tracks.size() == 2);
}

TEST_CASE("A track is parted at the edge of an area that has a track width of its own") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    board.rules.trackWidth = fromMm(0.3);
    const int net = board.addNet("SIG");
    using ctrlboard::core::layTrack;
    // No such area: one track of the width of the net.
    REQUIRE(layTrack(board, net, 0, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)}) == 1);
    REQUIRE(board.tracks[0].width == fromMm(0.3));
    REQUIRE(layTrack(board, net, 0, {fromMm(5), fromMm(10)}, {fromMm(5), fromMm(10)}) == 0);
    board.tracks.clear();
    // An area from 15 to 25 with tracks 0.1 wide: wide, narrow, wide, parted exactly at its edges.
    board.ruleAreas.push_back({"fine", -1, {{fromMm(15), fromMm(5)}, {fromMm(25), fromMm(5)}, {fromMm(25), fromMm(15)}, {fromMm(15), fromMm(15)}}, 0, 0, fromMm(0.1)});
    REQUIRE(layTrack(board, net, 0, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)}) == 3);
    REQUIRE(board.tracks[0].b == Point{fromMm(15), fromMm(10)});
    REQUIRE(board.tracks[0].width == fromMm(0.3));
    REQUIRE(board.tracks[1].a == board.tracks[0].b);
    REQUIRE(board.tracks[1].b == Point{fromMm(25), fromMm(10)});
    REQUIRE(board.tracks[1].width == fromMm(0.1));
    REQUIRE(board.tracks[2].a == board.tracks[1].b);
    REQUIRE(board.tracks[2].b == Point{fromMm(35), fromMm(10)});
    REQUIRE(board.tracks[2].width == fromMm(0.3));
    board.tracks.clear();
    // Ending inside, wholly inside, wholly outside, and slanting through a corner region.
    REQUIRE(layTrack(board, net, 0, {fromMm(5), fromMm(10)}, {fromMm(20), fromMm(10)}) == 2);
    REQUIRE(board.tracks[1].width == fromMm(0.1));
    REQUIRE(layTrack(board, net, 0, {fromMm(17), fromMm(8)}, {fromMm(22), fromMm(12)}) == 1);
    REQUIRE(board.tracks.back().width == fromMm(0.1));
    REQUIRE(layTrack(board, net, 0, {fromMm(5), fromMm(2)}, {fromMm(35), fromMm(2)}) == 1);
    REQUIRE(board.tracks.back().width == fromMm(0.3));
    board.tracks.clear();
    REQUIRE(layTrack(board, net, 0, {fromMm(10), fromMm(0)}, {fromMm(30), fromMm(20)}) == 3);   // in at (15,5), out at (25,15)
    REQUIRE(board.tracks[1].a == Point{fromMm(15), fromMm(5)});
    REQUIRE(board.tracks[1].b == Point{fromMm(25), fromMm(15)});
    board.tracks.clear();
    // A width asked for by name is kept everywhere; an area of another layer says nothing.
    REQUIRE(layTrack(board, net, 0, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)}, fromMm(0.5)) == 1);
    REQUIRE(board.tracks[0].width == fromMm(0.5));
    board.ruleAreas[0].layer = 1;
    REQUIRE(layTrack(board, net, 0, {fromMm(5), fromMm(11)}, {fromMm(35), fromMm(11)}) == 1);
    board.ruleAreas[0].layer = -1;
    // Kept in the file.
    const Board loaded = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    REQUIRE(loaded.ruleAreas == board.ruleAreas);
    REQUIRE(loaded.ruleAreas[0].trackWidth == fromMm(0.1));
}

TEST_CASE("Placing all parts anew leaves a connector that reaches over the edge where it is") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    // A connector at the left edge, its room 2 mm over it; and parts scattered over it.
    Footprint usb = test::chip("J1", 2, 10);
    usb.graphics.push_back({});
    usb.graphics.back().kind = FootprintGraphic::Kind::Polygon;
    usb.graphics.back().layer = DrawLayer::Courtyard;
    usb.graphics.back().points = {{-fromMm(4), -fromMm(4)}, {fromMm(4), -fromMm(4)}, {fromMm(4), fromMm(4)}, {-fromMm(4), fromMm(4)}};
    board.footprints = {usb, test::chip("R1", 3, 10), test::chip("R2", 4, 11), test::chip("R3", 15, 10)};
    PlaceOptions all;
    all.onlyOutside = false;
    const PlaceResult placed = autoPlace(board, all);
    REQUIRE(placed.atEdge == std::vector<std::string>{"J1"});
    REQUIRE(placed.noRoom.empty());
    REQUIRE(placed.placed == 3);
    REQUIRE(board.footprints[0].position == Point{fromMm(2), fromMm(10)});
    // The others keep out of its room: none nearer than 4 mm to its middle on both axes.
    for (std::size_t i = 1; i < board.footprints.size(); ++i) {
        const Point at = board.footprints[i].position;
        REQUIRE((std::abs(at.x - fromMm(2)) >= fromMm(4) || std::abs(at.y - fromMm(10)) >= fromMm(4)));
    }
    // Placing only what stands outside the board never touched it, and still does not name it.
    Board again = board;
    again.footprints[3].position = {fromMm(50), fromMm(50)};
    const PlaceResult outside = autoPlace(again);
    REQUIRE(outside.atEdge.empty());
    REQUIRE(outside.placed == 1);
    REQUIRE(again.footprints[0].position == Point{fromMm(2), fromMm(10)});
}

TEST_CASE("The values of the fields of a transistor are read with their units, the Foster network too") {
    namespace loss = ctrlboard::core::loss;
    REQUIRE(loss::quantity("7 mOhm at VGS 5 V") == Catch::Approx(0.007));
    REQUIRE(loss::quantity("6 nC") == Catch::Approx(6e-9));
    REQUIRE(loss::quantity("8.519 K/W") == Catch::Approx(8.519));
    REQUIRE(loss::quantity("100 V") == Catch::Approx(100));
    REQUIRE(loss::quantity("500 kHz") == Catch::Approx(5e5));
    REQUIRE(loss::quantity("2 µs") == Catch::Approx(2e-6));
    REQUIRE(std::isnan(loss::quantity("none")));
    const auto foster = loss::fosterOf("1.08,0.00374; 0.238,0.00304; 0.0935,0.000444");
    REQUIRE(foster.size() == 3);
    REQUIRE(foster[1].first == Catch::Approx(0.238));
    // The Foster network ends at RthJC (1.414 K/W) and has risen by 1 - 1/e of its first term after its tau.
    REQUIRE(loss::zth(foster, 100) == Catch::Approx(1.4115).margin(1e-4));
    REQUIRE(loss::zth({{1.0, 0.01}}, 0.01) == Catch::Approx(1 - std::exp(-1.0)));
    std::vector<std::string> missing;
    const loss::Transistor t = loss::transistorFrom({{"RDS(on) max", "3.2 mOhm"}, {"QG", "10.5 nC"}}, &missing);
    REQUIRE(t.rds == Catch::Approx(0.0032));
    REQUIRE(missing == std::vector<std::string>{"QGS", "QGD", "QOSS", "RthJC"});
}

TEST_CASE("An IGBT switch of a three-phase inverter loses by its forward lines and its switching energies") {
    using namespace ctrlboard::core::loss;
    const std::map<std::string, std::string> fields = {
        {"mpn", "TEST-IGBT"}, {"VCE(sat)", "1.65 V at 15 A"}, {"VCE0", "0.8 V"}, {"VF", "1.7 V at 15 A"}, {"VF0", "0.9 V"},
        {"Eon", "0.4 mJ at 300 V, 15 A"}, {"Eoff", "0.5 mJ at 300 V, 15 A"}, {"Err", "0.2 mJ at 300 V, 15 A"},
        {"RthJC", "2 K/W"}, {"RthJC diode", "3 K/W"}, {"Voltage", "600 V"}, {"Current", "15 A"}};
    std::vector<std::string> missing;
    const Igbt t = igbtFrom(fields, &missing);
    CHECK(missing.empty());
    CHECK(t.rce == Catch::Approx(0.85 / 15));
    CHECK(t.eVoltage == Catch::Approx(300));
    CHECK(t.eCurrent == Catch::Approx(15));
    CHECK(conditionsOf("0.45 mJ at 300 V, 15 A") == std::pair<double, double>{300, 15});
    Inverter op;  // 300 V, 10 A RMS, 10 kHz, m 0.9, cos phi 0.85, 40 °C, 0.5 K/W for the module
    const InverterLosses l = inverterLosses(t, op);
    CHECK(l.peak == Catch::Approx(14.142).epsilon(1e-4));
    CHECK(l.igbtSwitching == Catch::Approx(2.7009).epsilon(1e-4));
    CHECK(l.diodeRecovery == Catch::Approx(0.6002).epsilon(1e-4));
    CHECK(l.igbtConduction == Catch::Approx(6.6230).epsilon(1e-4));
    CHECK(l.diodeConduction == Catch::Approx(1.2761).epsilon(1e-4));
    CHECK(l.total == Catch::Approx(67.20).epsilon(1e-3));
    CHECK(l.caseTemperature == Catch::Approx(73.60).epsilon(1e-3));
    CHECK(l.igbtJunction == Catch::Approx(92.25).epsilon(1e-3));
    CHECK(l.diodeJunction == Catch::Approx(79.23).epsilon(1e-3));
    CHECK(l.efficiency == Catch::Approx(0.9731).epsilon(1e-3));
    CHECK(l.converged);
    // Missing energies are named; the lines without a knee take two thirds of the drop.
    std::vector<std::string> lacking;
    const Igbt bare = igbtFrom({{"VCE(sat)", "1.5 V at 10 A"}}, &lacking);
    CHECK(bare.vce0 == Catch::Approx(1.0));
    CHECK(std::find(lacking.begin(), lacking.end(), "Eon") != lacking.end());
}

TEST_CASE("A silicon MOSFET pays the recovery of the opposite body diode when it switches on hard") {
    using namespace ctrlboard::core::loss;
    Transistor t;
    t.rds = 0.01, t.qgs = 5e-9, t.qgd = 3e-9, t.qrr = 100e-9;
    Operation op;  // 48 V, 500 kHz, hard switched
    CHECK(losses(t, op).reverseRecovery == Catch::Approx(100e-9 * 48 * 500e3));
    op.hardSwitched = false;
    CHECK(losses(t, op).reverseRecovery == 0);
}

namespace {

// Connectivity as it was found before the sweep: every pair of a net tried, joined at once.
std::vector<int> groupsPairByPair(const ctrlboard::core::Board& board) {
    using namespace ctrlboard::core;
    const std::vector<CopperItem> items = collectCopper(board);
    const int count = static_cast<int>(items.size());
    std::vector<int> parent(count);
    std::iota(parent.begin(), parent.end(), 0);
    const auto root = [&](int i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    std::map<int, std::vector<int>> byNet;
    for (int i = 0; i < count; ++i) {
        if (items[i].net > 0) byNet[items[i].net].push_back(i);
    }
    for (const auto& [net, members] : byNet) {
        for (std::size_t a = 0; a < members.size(); ++a) {
            for (std::size_t b = a + 1; b < members.size(); ++b) {
                const CopperItem& first = items[members[a]];
                const CopperItem& second = items[members[b]];
                if (first.sharesLayer(second) && first.shape.min().x <= second.shape.max().x + 1 && second.shape.min().x <= first.shape.max().x + 1 &&
                    first.shape.min().y <= second.shape.max().y + 1 && second.shape.min().y <= first.shape.max().y + 1 &&
                    distance(first.shape, second.shape) <= 1.0) {
                    parent[root(members[a])] = root(members[b]);
                }
            }
        }
    }
    std::vector<int> group(count);
    for (int i = 0; i < count; ++i) group[i] = root(i);
    return group;
}

}  // namespace

TEST_CASE("connectivity found by a sweep gives the very groups every pair tried one by one gave") {
    using namespace ctrlboard;
    // A board of pours, tracks, vias and pads: the example of the eval board, and a made-up one with stacked items.
    core::Board board;
    board.setRectangularOutline(core::fromMm(40), core::fromMm(30));
    const int gnd = board.addNet("GND"), sig = board.addNet("SIG");
    for (int i = 0; i < 30; ++i) {
        const double x = 2 + i * 1.2;
        board.tracks.push_back({i % 3 ? gnd : sig, i % 2, {core::fromMm(x), core::fromMm(5)}, {core::fromMm(x + 1.3), core::fromMm(5 + (i % 4))}, core::fromMm(0.3)});
        core::Via via;
        via.position = {core::fromMm(x), core::fromMm(5)};
        via.net = i % 3 ? gnd : sig;
        board.vias.push_back(via);
    }
    const std::vector<int> expected = groupsPairByPair(board);
    REQUIRE(core::findConnectivity(board).group == expected);

    const std::string example = std::string(CTRLBOARD_TEST_DATA) + "/../../examples/ctrl32-eval/";
    for (const auto& entry : std::filesystem::directory_iterator(example)) {
        if (entry.path().extension() != ".ctrlboard") continue;
        const core::Board real = io::loadBoard(entry.path().string());
        INFO(entry.path().filename().string());
        CHECK(core::findConnectivity(real).group == groupsPairByPair(real));
    }
}

TEST_CASE("IPC-7351B land patterns are worked out from the dimensions of the package") {
    namespace ipc = ctrlboard::core::ipc;
    using Catch::Approx;
    const auto padsOf = [](const ipc::Package& package) { return makePackage(ipc::ipcPackage(package)).pads; };
    // The very pads of KiCad's library, which works them out by the same equations from the same
    // drawings: SOIC-8 (JEDEC MS-012AA), LQFP-64 10 x 10 mm, QFN-32 5 x 5 mm, resistor 0805.
    ipc::Package soic;
    soic.family = ipc::Family::Soic;
    soic.pins = 8;
    soic.pitch = 1.27;
    soic.span = {5.8, 6.2};
    soic.length = {0.4, 1.27};
    soic.width = {0.31, 0.51};
    soic.bodyX = 3.9;
    soic.bodyY = 4.9;
    soic.height = 1.75;
    std::vector<ipc::Land> lands;
    const PackageSpec soicSpec = ipc::ipcPackage(soic, &lands);
    REQUIRE(lands.size() == 1);
    CHECK(lands[0].z == Approx(6.9));
    CHECK(lands[0].g == Approx(3.0));
    CHECK(lands[0].x == Approx(0.6));
    CHECK(soicSpec.name == "SOIC127P600X175-8N");
    const std::vector<Pad> soicPads = makePackage(soicSpec).pads;
    REQUIRE(soicPads.size() == 8);
    CHECK(soicPads[0].offset == Point{-fromMm(2.475), fromMm(1.905)});
    CHECK(soicPads[0].width == fromMm(1.95));
    CHECK(soicPads[0].height == fromMm(0.6));

    ipc::Package lqfp;
    lqfp.family = ipc::Family::Qfp;
    lqfp.pins = 64;
    lqfp.pitch = 0.5;
    lqfp.span = {11.8, 12.2};
    lqfp.length = {0.45, 0.75};
    lqfp.width = {0.17, 0.27};
    lqfp.bodyX = lqfp.bodyY = 10;
    lqfp.height = 1.6;
    const std::vector<Pad> lqfpPads = padsOf(lqfp);
    REQUIRE(lqfpPads.size() == 64);
    CHECK(lqfpPads[0].offset == Point{-fromMm(5.675), fromMm(3.75)});
    CHECK(lqfpPads[0].width == fromMm(1.55));
    CHECK(lqfpPads[0].height == fromMm(0.3));
    CHECK(lqfpPads[16].offset == Point{-fromMm(3.75), -fromMm(5.675)});   // the bottom row, pads standing
    CHECK(lqfpPads[16].height == fromMm(1.55));
    CHECK(ipc::ipcName(lqfp) == "QFP50P1200X1200X160-64N");

    ipc::Package qfn;
    qfn.family = ipc::Family::Qfn;
    qfn.pins = 32;
    qfn.pitch = 0.5;
    qfn.span = {4.9, 5.1};
    qfn.length = {0.3, 0.5};
    qfn.width = {0.18, 0.3};
    qfn.height = 1.0;
    qfn.thermalX = qfn.thermalY = 3.45;
    const std::vector<Pad> qfnPads = padsOf(qfn);
    REQUIRE(qfnPads.size() == 33);
    CHECK(qfnPads[0].offset == Point{-fromMm(2.4375), fromMm(1.75)});
    CHECK(qfnPads[0].width == fromMm(0.875));
    CHECK(qfnPads[0].height == fromMm(0.25));
    CHECK(qfnPads[32].width == fromMm(3.45));
    CHECK(ipc::ipcName(qfn) == "QFN50P500X500X100-33N");

    ipc::Package r0805;
    r0805.family = ipc::Family::Resistor;
    r0805.pins = 2;
    r0805.span = {1.85, 2.15};
    r0805.width = {1.1, 1.4};
    r0805.length = {0.15, 0.65};
    r0805.height = 0.65;
    const std::vector<Pad> rPads = padsOf(r0805);
    REQUIRE(rPads.size() == 2);
    CHECK(rPads[0].offset == Point{-fromMm(0.9125), 0});
    CHECK(rPads[0].width == fromMm(1.025));
    CHECK(rPads[0].height == fromMm(1.4));
    CHECK(ipc::ipcName(r0805) == "RESC2012X65N");

    // Most material gives larger pads than nominal, nominal larger than least, and a wider courtyard.
    std::vector<ipc::Land> most, least;
    soic.density = ipc::Density::Most;
    ipc::ipcPackage(soic, &most);
    soic.density = ipc::Density::Least;
    ipc::ipcPackage(soic, &least);
    CHECK(most[0].z > lands[0].z);
    CHECK(lands[0].z > least[0].z);
    CHECK(most[0].g < lands[0].g);
    CHECK(most[0].courtyard == Approx(0.5));
    CHECK(least[0].courtyard == Approx(0.1));
    CHECK(ipc::ipcName(soic).back() == 'L');
    // Chips below 0603 get the fillets of small parts and a finer step: 0402 (1005 metric).
    const ipc::Fillets small = ipc::fillets(ipc::Lead::Chip, ipc::Density::Nominal, 0, 1.0);
    CHECK(small.toe == Approx(0.2));
    CHECK(small.round == Approx(0.02));
    // Fine pitch gull-wings have a negative side fillet.
    CHECK(ipc::fillets(ipc::Lead::GullWing, ipc::Density::Nominal, 0.5).side == Approx(-0.02));
    CHECK(ipc::fillets(ipc::Lead::GullWing, ipc::Density::Nominal, 0.65).side == Approx(0.03));

    // A QFN whose pad under the body comes within 0.2 mm of the pads: they are shortened at the heel.
    ipc::Package tight = qfn;
    tight.thermalX = tight.thermalY = 3.8;
    std::vector<ipc::Land> shortened;
    ipc::ipcPackage(tight, &shortened);
    CHECK(shortened[0].g == Approx(4.2));
    CHECK(shortened[0].z == Approx(5.75));
    CHECK_FALSE(shortened[0].notes.empty());

    // Unlike sides: a QFN 3 x 4 mm with 4 pads on the bottom and top, 6 on the left and right.
    ipc::Package oblong = qfn;
    oblong.pins = 20;
    oblong.pinsAcross = 4;
    oblong.span = {2.9, 3.1};
    oblong.spanY = {3.9, 4.1};
    oblong.thermalX = 1.6;
    oblong.thermalY = 2.6;
    std::vector<ipc::Land> two;
    const PackageSpec oblongSpec = ipc::ipcPackage(oblong, &two);
    REQUIRE(two.size() == 2);
    CHECK(two[1].z - two[0].z == Approx(1.0));
    CHECK(oblongSpec.name == "QFN50P300X400X100-21N");
    const std::vector<Pad> oblongPads = makePackage(oblongSpec).pads;
    REQUIRE(oblongPads.size() == 21);
    CHECK(oblongPads[0].offset.x == -fromMm(two[0].span() / 2));
    CHECK(oblongPads[0].offset.y == fromMm(1.25));
    CHECK(oblongPads[6].offset == Point{-fromMm(0.75), -fromMm(two[1].span() / 2)});
    CHECK(oblongPads[10].offset.x == fromMm(two[0].span() / 2));
    CHECK(oblongPads[19].offset == Point{-fromMm(0.75), fromMm(two[1].span() / 2)});

    // Terminations pulled back from the body edge: no toe fillet is asked for, and the tips stand
    // 0.2 mm further in - 4.7 + 0 + sqrt(0.2^2 + 0.1^2 + 0.05^2) = 4.93, so 4.95 against 5.75.
    ipc::Package back = qfn;
    back.thermalX = back.thermalY = 0;
    back.pins = 24;
    back.pullBack = {0.1, 0.1};
    std::vector<ipc::Land> pulled;
    ipc::ipcPackage(back, &pulled);
    CHECK(pulled[0].z == Approx(4.95));

    // Dimensions that make no sense are refused, with what is wrong.
    ipc::Package wrong = soic;
    wrong.width = {};
    CHECK_THROWS_WITH(ipc::ipcPackage(wrong), "the lead width is missing");
    wrong = soic;
    wrong.length = {3.2, 3.5};
    CHECK_THROWS_WITH(ipc::ipcPackage(wrong), "the leads are longer than half the span");
    wrong = soic;
    wrong.pins = 7;
    CHECK_THROWS_WITH(ipc::ipcPackage(wrong), "two rows need an even number of pads");
    wrong = lqfp;
    wrong.width = {0.45, 0.55};
    CHECK_THROWS_WITH(ipc::ipcPackage(wrong), "the pads would be wider than the pitch");
    wrong = back;
    wrong.pins = 32;   // eight a side would meet the next row at the corners
    CHECK_THROWS_WITH(ipc::ipcPackage(wrong), "the rows of pads run into each other at the corners");
}

TEST_CASE("IPC-7351B: SOT packages with unlike sides and ball grids") {
    namespace ipc = ctrlboard::core::ipc;
    using Catch::Approx;
    // SOT-23-5 (JEDEC MO-178 AA): three leads down the left, two at the ends of the right.
    ipc::Package sot;
    sot.family = ipc::Family::Sot;
    sot.pins = 6;
    sot.skip = {5};
    sot.pitch = 0.95;
    sot.span = {2.6, 3.0};
    sot.length = {0.3, 0.6};
    sot.width = {0.3, 0.5};
    sot.bodyX = 1.6;
    sot.bodyY = 2.9;
    sot.height = 1.45;
    std::vector<ipc::Land> lands;
    const PackageSpec spec = ipc::ipcPackage(sot, &lands);
    // Z = 2.6 + 0.7 + sqrt(0.4^2 + 0.1^2 + 0.05^2) = 3.715; S = 1.4..2.4 with an RMS tolerance of
    // 0.583, G = 2.19 - 0.7 - 0.594 = 0.898; X = 0.3 + 0.06 + 0.229 = 0.589.
    CHECK(lands[0].z == Approx(3.7));
    CHECK(lands[0].g == Approx(0.9));
    CHECK(lands[0].x == Approx(0.6));
    CHECK(spec.name == "SOT95P280X145-5N");
    const std::vector<Pad> pads = makePackage(spec).pads;
    REQUIRE(pads.size() == 5);
    CHECK(pads[3].name == "4");
    CHECK(pads[3].offset == Point{fromMm(1.15), -fromMm(0.95)});
    CHECK(pads[4].offset == Point{fromMm(1.15), fromMm(0.95)});

    // SOT-23 (TO-236): pads 1 and 2 on the left, 3 in the middle of the right.
    ipc::Package three = sot;
    three.pins = 4;
    three.secondRow = 1;
    three.skip = {2};
    three.pitch = 0.95;
    const std::vector<Pad> trio = makePackage(ipc::ipcPackage(three)).pads;
    REQUIRE(trio.size() == 3);
    CHECK(trio[0].offset.y == fromMm(0.95));
    CHECK(trio[1].offset.y == -fromMm(0.95));
    CHECK(trio[2].offset == Point{fromMm(1.15), 0});
    CHECK(ipc::ipcName(three) == "SOT95P280X145-3N");

    // SOT-223: three leads on the left, the tab on the right with its own width.
    ipc::Package tab;
    tab.family = ipc::Family::Sot;
    tab.pins = 4;
    tab.secondRow = 1;
    tab.pitch = 2.3;
    tab.span = {6.7, 7.3};
    tab.length = {0.75, 1.1};
    tab.width = {0.6, 0.84};
    tab.secondWidth = {2.9, 3.1};
    tab.bodyX = 3.5;
    tab.bodyY = 6.5;
    std::vector<ipc::Land> two;
    const std::vector<Pad> sot223 = makePackage(ipc::ipcPackage(tab, &two)).pads;
    REQUIRE(two.size() == 2);
    REQUIRE(sot223.size() == 4);
    CHECK(sot223[3].height == fromMm(two[1].x));
    CHECK(two[1].x > 3.0);
    CHECK(sot223[0].height == fromMm(two[0].x));

    // Ball grids: the land is the most size of the land variation of IPC-7351B for the ball.
    CHECK(ipc::bgaLand(0.5, true) == Approx(0.45));
    CHECK(ipc::bgaLand(0.3, true) == Approx(0.25));
    CHECK(ipc::bgaLand(0.3, false) == Approx(0.38));
    std::string note;
    CHECK(ipc::bgaLand(0.242, true, &note) == Approx(0.20));   // between rows: the smaller ball
    CHECK_FALSE(note.empty());
    CHECK_THROWS(ipc::bgaLand(0.1, true));
    ipc::Package bga;
    bga.family = ipc::Family::Bga;
    bga.pins = 100;
    bga.columns = 10;
    bga.pitch = 0.8;
    bga.ball = 0.4;
    bga.bodyX = bga.bodyY = 9;
    bga.height = 1.2;
    bga.skip = {1};
    std::vector<ipc::Land> ball;
    const PackageSpec grid = ipc::ipcPackage(bga, &ball);
    CHECK(grid.name == "BGA99C80P10X10_900X900X120N");
    CHECK(ball[0].courtyard == Approx(1.0));
    const std::vector<Pad> balls = makePackage(grid).pads;
    REQUIRE(balls.size() == 99);
    CHECK(balls[0].name == "A2");
    CHECK(balls[0].width == fromMm(0.35));
    CHECK(balls[0].shape == PadShape::Circle);
    ipc::Package tight = bga;
    tight.pitch = 0.35;   // lands of 0.35 mm would touch
    CHECK_THROWS_WITH(ipc::ipcPackage(tight), "the lands would be wider than the pitch");
    tight = bga;
    tight.bodyX = 5;
    CHECK_THROWS_WITH(ipc::ipcPackage(tight), "the grid of balls does not fit on the body");
}

TEST_CASE("IPC-7351B: MELF end caps, and pads with rounded corners by IPC-7351C") {
    namespace ipc = ctrlboard::core::ipc;
    // A MiniMELF diode (SOD-80): 3.3 to 3.7 mm long, 1.4 to 1.6 mm across, end caps 0.25 to 0.5 mm.
    ipc::Package melf;
    melf.family = ipc::Family::MelfDiode;
    melf.pins = 2;
    melf.span = {3.3, 3.7};
    melf.width = {1.4, 1.6};
    melf.length = {0.25, 0.5};
    std::vector<ipc::Land> lands;
    const PackageSpec spec = ipc::ipcPackage(melf, &lands);
    CHECK(spec.name == "DIOMELF3515N");
    // Worked by hand with table 3-9 (toe 0.4, heel 0.1, side 0.05 at level B), F 0.1, P 0.05:
    // Z = 3.3 + 0.8 + sqrt(0.4^2 + 0.0125) = 4.515 -> 4.50; S = 2.3..3.2 with RMS 0.534,
    // G = 3.017 - 0.2 - sqrt(0.285 + 0.0125) = 2.272 -> 2.25; X = 1.4 + 0.1 + sqrt(0.04 + 0.0125) = 1.729 -> 1.75.
    REQUIRE(lands.size() == 1);
    CHECK(lands[0].z == Catch::Approx(4.5));
    CHECK(lands[0].g == Catch::Approx(2.25));
    CHECK(lands[0].x == Catch::Approx(1.75));
    CHECK(lands[0].courtyard == Catch::Approx(0.25));
    melf.family = ipc::Family::MelfResistor;
    melf.density = ipc::Density::Most;
    CHECK(ipc::ipcPackage(melf).name == "RESMELF3515M");
    CHECK(ipc::fillets(ipc::Lead::Melf, ipc::Density::Least).toe == Catch::Approx(0.2));
    CHECK(ipc::fillets(ipc::Lead::Melf, ipc::Density::Most).heel == Catch::Approx(0.2));

    // Rounded corners: a quarter of the shorter side, 0.25 mm at most - on the pads under the body too.
    CHECK(ipcCornerRatio(fromMm(0.6), fromMm(1.5)) == Catch::Approx(0.25));
    CHECK(ipcCornerRatio(fromMm(2.0), fromMm(1.125)) == Catch::Approx(0.25 / 1.125));
    ipc::Package qfn;
    qfn.family = ipc::Family::Qfn;
    qfn.pins = 16;
    qfn.pitch = 0.5;
    qfn.span = {2.9, 3.1};
    qfn.width = {0.18, 0.3};
    qfn.length = {0.3, 0.5};
    qfn.thermalX = qfn.thermalY = 1.7;
    qfn.rounded = true;
    const Footprint rounded = makePackage(ipc::ipcPackage(qfn));
    REQUIRE(rounded.pads.size() == 17);
    for (const Pad& pad : rounded.pads) {
        CHECK(pad.shape == PadShape::RoundRect);
        CHECK(pad.cornerRatio * static_cast<double>(std::min(pad.width, pad.height)) <= 250'000.0 + 1);
    }
    CHECK(rounded.pads.back().cornerRatio == Catch::Approx(0.25 / 1.7));   // the pad under the body: 0.25 mm
    qfn.rounded = false;
    CHECK(makePackage(ipc::ipcPackage(qfn)).pads[0].shape == PadShape::Rect);
}

TEST_CASE("A text in a font drawn as outlines is filled with strokes of a fine pen") {
    REQUIRE(outlineFontAvailable("Sans"));
    REQUIRE(outlineFontAvailable("Sans Bold"));
    REQUIRE(outlineFontAvailable("DejaVu Sans"));
    REQUIRE_FALSE(outlineFontAvailable("No Such Font 1234"));
    REQUIRE(outlineFontUsed("No Such Font 1234") == "Sans");
    REQUIRE(outlineFontUsed("sans bold") == "Sans Bold");
    REQUIRE(outlineFontNames().at(0) == "Sans");
    REQUIRE(outlinePen(fromMm(2)) == fromMm(0.05));
    REQUIRE(outlinePen(fromMm(0.5)) == fromMm(0.04));

    // A capital I, 2 mm tall, around (10, 10): a bar. Every point inside it is covered by the pen, nothing
    // reaches beyond it by more than a rounding.
    const Coord height = fromMm(2), pen = outlinePen(height);
    const std::vector<std::pair<Point, Point>> strokes = outlineTextStrokes("I", "Sans", {fromMm(10), fromMm(10)}, height);
    REQUIRE(strokes.size() > 20);
    Coord low = strokes[0].first.y, high = low, left = strokes[0].first.x, right = left;
    for (const auto& [a, b] : strokes) {
        low = std::min({low, a.y, b.y}), high = std::max({high, a.y, b.y});
        left = std::min({left, a.x, b.x}), right = std::max({right, a.x, b.x});
    }
    // The ink is the capital's height and lies around the place.
    REQUIRE(std::abs((high - low + pen) - height) < fromMm(0.03));
    REQUIRE(std::abs((low + high) / 2 - fromMm(10)) < fromMm(0.03));
    REQUIRE(std::abs((left + right) / 2 - fromMm(10)) < fromMm(0.01));
    const auto covered = [&](double x, double y) {
        for (const auto& [a, b] : strokes) {
            if (pointSegmentDistance({x, y}, toVec(a), toVec(b)) <= static_cast<double>(pen) / 2 + 1) return true;
        }
        return false;
    };
    const double stemLeft = static_cast<double>(left) - static_cast<double>(pen) / 2, stemRight = static_cast<double>(right) + static_cast<double>(pen) / 2;
    for (double y = static_cast<double>(low); y <= static_cast<double>(high); y += 37'000) {
        for (double x = stemLeft + 15'000; x <= stemRight - 15'000; x += 23'000) REQUIRE(covered(x, y));
    }
    REQUIRE_FALSE(covered(stemRight + 20'000, fromMm(10)));
    REQUIRE_FALSE(covered(stemLeft - 20'000, fromMm(10)));
    // An O has a hole: its middle stays empty.
    const std::vector<std::pair<Point, Point>> o = outlineTextStrokes("O", "Sans", {0, 0}, height);
    for (const auto& [a, b] : o) REQUIRE(pointSegmentDistance({0, 0}, toVec(a), toVec(b)) > static_cast<double>(pen));
    // Turned by 90 degrees the bar stands across; mirrored it is the same bar.
    const auto turned = outlineTextStrokes("I", "Sans", {0, 0}, height, 90);
    Coord turnedWide = 0;
    for (const auto& [a, b] : turned) turnedWide = std::max({turnedWide, std::abs(a.x), std::abs(b.x)});
    REQUIRE(std::abs(2 * turnedWide + pen - height) < fromMm(0.03));
    // A font not on this machine is written in Sans.
    REQUIRE(outlineTextStrokes("Hello", "No Such Font 1234", {0, 0}, height) == outlineTextStrokes("Hello", "Sans", {0, 0}, height));

    // As the text of a drawing: its pen is the fine pen, and it keeps its font in the file.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    FootprintGraphic text;
    text.kind = FootprintGraphic::Kind::Text;
    text.text = "ctrlBOARD";
    text.size = height;
    text.a = {fromMm(15), fromMm(10)};
    text.font = "Sans Bold";
    text.width = fromMm(0.3);
    board.drawings.push_back(text);
    REQUIRE(textPenWidth(board.drawings[0]) == pen);
    const std::vector<PlacedGraphic> placed = placedGraphics(board);
    const auto drawn = std::find_if(placed.begin(), placed.end(), [](const PlacedGraphic& g) { return g.graphic && g.graphic->kind == FootprintGraphic::Kind::Text; });
    REQUIRE(drawn != placed.end());
    REQUIRE(placedTextStrokes(*drawn) == outlineTextStrokes("ctrlBOARD", "Sans Bold", {fromMm(15), fromMm(10)}, height));
    REQUIRE(ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board)).drawings[0].font == "Sans Bold");
    board.drawings[0].font.clear();
    REQUIRE(ctrlboard::io::writeBoard(board).find("\"font\"") == std::string::npos);
}

TEST_CASE("The packages of the basic library wear a body, silkscreen and a courtyard around their pads") {
    for (const char* name : {"SOT-23", "SOT-23-5", "SOT-23-6", "SOT-223", "SOIC-8_3.9mm_P1.27mm", "TSSOP-20_4.4mm_P0.65mm",
                             "QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm", "PinHeader_1x04_P2.54mm", "PinHeader_2x05_P2.54mm"}) {
        INFO(name);
        const Footprint footprint = basicFootprints().at(name);
        Coord left = 0, right = 0, bottom = 0, top = 0;
        int courtyard = 0, fab = 0, silk = 0;
        for (const FootprintGraphic& g : footprint.graphics) {
            if (g.kind != FootprintGraphic::Kind::Line) continue;
            if (g.layer == DrawLayer::Courtyard) {
                ++courtyard;
                left = std::min({left, g.a.x, g.b.x}), right = std::max({right, g.a.x, g.b.x});
                bottom = std::min({bottom, g.a.y, g.b.y}), top = std::max({top, g.a.y, g.b.y});
            }
            fab += g.layer == DrawLayer::Fabrication;
            silk += g.layer == DrawLayer::Silkscreen;
        }
        REQUIRE(courtyard == 4);
        REQUIRE(fab >= 4);
        REQUIRE(silk >= 1);
        for (const Pad& pad : footprint.pads) {  // every pad inside the courtyard
            REQUIRE(pad.offset.x - pad.width / 2 >= left);
            REQUIRE(pad.offset.x + pad.width / 2 <= right);
            REQUIRE(pad.offset.y - pad.height / 2 >= bottom);
            REQUIRE(pad.offset.y + pad.height / 2 <= top);
        }
    }
}

TEST_CASE("Areas between the footprints of a group join it and move, turn and flip with it") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(40));
    board.copperLayers = 4;
    board.footprints = {test::chip("R1", 10, 10), test::chip("R2", 20, 10), test::chip("R3", 40, 30)};
    const int gnd = board.addNet("GND");
    const auto square = [](double x, double y, double size) {
        return std::vector<Point>{{fromMm(x), fromMm(y)}, {fromMm(x + size), fromMm(y)}, {fromMm(x + size), fromMm(y + size)}, {fromMm(x), fromMm(y + size)}};
    };
    Zone under;
    under.net = gnd;
    under.layer = 1;
    under.outline = square(13, 9.7, 0.5);   // between R1 and R2
    under.keepIslands = true;             // nothing of GND there: kept for the test
    Zone whole;                            // over the whole board: never part of a group
    whole.net = gnd;
    whole.layer = 3;
    Zone away = under;
    away.outline = square(30, 25, 2);
    board.zones = {under, whole, away};
    Keepout keep;
    keep.layer = 0;
    keep.outline = square(15, 9.6, 0.5);
    board.keepouts = {keep};
    RuleArea rules;
    rules.name = "fine";
    rules.outline = square(12, 9.7, 0.4);
    board.ruleAreas = {rules};
    fillZones(board);
    REQUIRE(!board.zones[0].fill.empty());
    const int group = board.freeGroup();
    board.footprints[0].group = board.footprints[1].group = group;
    REQUIRE(board.groupCopper(group) == 3);   // the small pour, the keepout and the area with rules
    REQUIRE(board.zones[0].group == group);
    REQUIRE(board.zones[1].group == 0);
    REQUIRE(board.zones[2].group == 0);
    REQUIRE(board.keepouts[0].group == group);
    REQUIRE(board.ruleAreas[0].group == group);
    // Kept in the file.
    const Board loaded = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    REQUIRE(loaded.zones[0].group == group);
    REQUIRE(loaded.keepouts[0].group == group);
    REQUIRE(loaded.ruleAreas[0].group == group);
    // Moved: the outlines go along, the pour is emptied to be poured again.
    REQUIRE(board.moveGroup(group, {fromMm(5), fromMm(2)}) == 2 + 3);
    REQUIRE(board.zones[0].outline[0] == Point{fromMm(18), fromMm(11.7)});
    REQUIRE(board.zones[0].fill.empty());
    REQUIRE(board.zones[2].outline == away.outline);
    REQUIRE(board.keepouts[0].outline[0] == Point{fromMm(20), fromMm(11.6)});
    REQUIRE(board.ruleAreas[0].outline[0] == Point{fromMm(17), fromMm(11.7)});
    // Turned a quarter round R1 (now at 15, 12): (18, 11.7) is 3 mm right, 0.3 mm down of it -> 0.3 mm right, 3 mm up.
    const Point pivot = board.footprints[0].position;
    REQUIRE(board.rotateGroup(group, pivot) == 2 + 3);
    REQUIRE(board.zones[0].outline[0] == Point{pivot.x + fromMm(0.3), pivot.y + fromMm(3)});
    // Flipped: to the mirrored layer (In1 of four -> In2), a keepout on the front to the back.
    REQUIRE(board.flipGroup(group, pivot) == 2 + 3);
    REQUIRE(board.zones[0].layer == 2);
    REQUIRE(board.keepouts[0].layer == 3);
    REQUIRE(board.ruleAreas[0].layer == -1);   // all layers stay all layers
    // Poured again where it is now.
    fillZones(board);
    REQUIRE(!board.zones[0].fill.empty());
    // Ungrouped when the group goes.
    REQUIRE(board.ungroupCopper(group) >= 3);
    REQUIRE(board.zones[0].group == 0);
    REQUIRE(board.keepouts[0].group == 0);
}

TEST_CASE("IPC-7351B: SOD, DPAK with its heat tab, and the standard outlines to start from") {
    namespace ipc = ctrlboard::core::ipc;
    using Catch::Approx;
    // Every standard outline gives a land pattern, each under its own name.
    std::set<std::string> names;
    for (const ipc::StandardPackage& standard : ipc::standardPackages()) {
        INFO(standard.name);
        const PackageSpec spec = ipc::ipcPackage(standard.package);
        CHECK(!makePackage(spec).pads.empty());
        CHECK(names.insert(spec.name).second);
    }
    CHECK(ipc::standardPackages().size() >= 20);
    const auto find = [](const std::string& name) {
        for (const ipc::StandardPackage& standard : ipc::standardPackages()) {
            if (standard.name.rfind(name, 0) == 0) return standard.package;
        }
        FAIL("no " + name);
        return ipc::Package{};
    };
    CHECK(ipc::ipcName(find("SOIC-8")) == "SOIC127P600X175-8N");
    CHECK(ipc::ipcName(find("SOT-23 (")) == "SOT95P237X112-3N");
    CHECK(ipc::ipcName(find("TSSOP-20")) == "SOP65P640X120-20N");
    // Four sides, the pad under the body, and the heat tab: ready too.
    CHECK(ipc::ipcName(find("LQFP-64")) == "QFP50P1200X1200X160-64N");
    CHECK(ipc::ipcName(find("QFN-32")) == "QFN50P500X500X100-33N");
    CHECK(ipc::ipcName(find("DPAK")) == "TO228P991X238-3N");
    CHECK(makePackage(ipc::ipcPackage(find("D2PAK"))).pads.size() == 3);
    CHECK(makePackage(ipc::ipcPackage(find("QFN-48"))).pads.size() == 49);
    // WQFN: the same terminals, 0.8 mm high, so another name; pulled back: the pads reach out less far.
    CHECK(ipc::ipcName(find("WQFN-32")) == "QFN50P500X500X80-33N");
    CHECK(ipc::ipcName(find("QFN-20 4x4 pulled")) == "PQFN50P400X400X100-21N");
    const std::vector<Pad> flush = makePackage(ipc::ipcPackage(find("QFN-20 4x4 ("))).pads;
    const std::vector<Pad> back = makePackage(ipc::ipcPackage(find("QFN-20 4x4 pulled"))).pads;
    REQUIRE(flush.size() == back.size());
    CHECK(-back[0].offset.x + back[0].width / 2 < -flush[0].offset.x + flush[0].width / 2);
    CHECK(ipc::standardPackages().size() == 44);
    // SOD-123: named in tenths as IPC-7351B does, two pads facing each other on X.
    const ipc::Package sod = find("SOD-123");
    CHECK(ipc::ipcName(sod) == "SOD3716X135N");
    const std::vector<Pad> diode = makePackage(ipc::ipcPackage(sod)).pads;
    REQUIRE(diode.size() == 2);
    CHECK(diode[0].offset.y == 0);
    CHECK(diode[1].offset.y == 0);
    CHECK(diode[0].offset.x == -diode[1].offset.x);
    CHECK(diode[0].width == diode[1].width);

    // DPAK (TO-252): three lead places, the middle one cut off, and the heat tab on the other side.
    ipc::Package dpak;
    dpak.family = ipc::Family::Dpak;
    dpak.pins = 3;
    dpak.skip = {2};
    dpak.pitch = 2.28;
    dpak.span = {9.40, 10.41};
    dpak.length = {1.40, 1.78};
    dpak.width = {0.63, 0.89};
    dpak.secondWidth = {4.95, 5.46};
    dpak.tabLength = {5.00, 5.60};
    dpak.height = 2.38;
    CHECK(ipc::ipcName(dpak) == "TO228P991X238-3N");
    std::vector<ipc::Land> lands;
    const PackageSpec spec = ipc::ipcPackage(dpak, &lands);
    REQUIRE(lands.size() == 2);
    const std::vector<Pad> pads = makePackage(spec).pads;
    REQUIRE(pads.size() == 3);
    const Pad& tab = pads[2];
    // The leads at +-2.28 mm on the left, the tab in the middle of the right; outer ends at the same distance.
    CHECK(pads[0].offset.x < 0);
    CHECK(std::abs(pads[0].offset.y) == fromMm(2.28));
    CHECK(tab.offset.x > 0);
    CHECK(tab.offset.y == 0);
    CHECK(tab.height == fromMm(lands[1].x));
    CHECK(tab.width > pads[0].width);   // longer across the row
    const Coord leadOuter = -pads[0].offset.x + pads[0].width / 2, tabOuter = tab.offset.x + tab.width / 2;
    CHECK(std::abs(leadOuter - tabOuter) <= 1);
    CHECK(tabOuter == fromMm(lands[0].z / 2));
    // Without the tab's sizes it cannot be worked out.
    ipc::Package missing = dpak;
    missing.tabLength = {};
    CHECK_THROWS_AS(ipc::ipcPackage(missing), std::invalid_argument);
}

TEST_CASE("A group in a group moves, turns and flips with the outer one, and comes apart level by level") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(40));
    board.footprints = {test::chip("R1", 10, 10), test::chip("R2", 20, 10), test::chip("C1", 30, 10), test::chip("C2", 40, 10)};
    const int net = board.addNet("A");
    board.tracks.push_back({net, 0, {fromMm(10.8), fromMm(10)}, {fromMm(19.2), fromMm(10)}, fromMm(0.2)});   // R1-R2
    board.tracks.push_back({net, 0, {fromMm(20.8), fromMm(10)}, {fromMm(29.2), fromMm(10)}, fromMm(0.2)});   // R2-C1: between the groups
    // R1 and R2 a group, with their track.
    const int inner = board.groupAround({0, 1});
    REQUIRE(board.groupCopper(inner) == 1);
    CHECK(board.tracks[0].group == inner);
    // That group and C1 in one around them: the inner one stays, C1 joins directly; the track between joins the outer.
    const int outer = board.groupAround({0, 2});
    CHECK(outer != inner);
    CHECK(board.groupParents.at(inner) == outer);
    CHECK(board.footprints[0].group == inner);
    CHECK(board.footprints[2].group == outer);
    CHECK(board.topGroup(inner) == outer);
    CHECK(board.inGroup(inner, outer));
    CHECK(!board.inGroup(outer, inner));
    CHECK(board.groupCopper(outer) == 1);
    CHECK(board.tracks[1].group == outer);
    // Kept in the file.
    const Board loaded = ctrlboard::io::readBoard(ctrlboard::io::writeBoard(board));
    CHECK(loaded.groupParents == board.groupParents);
    // The outer group moves everything; C2 stays.
    REQUIRE(board.moveGroup(outer, {fromMm(1), fromMm(2)}) == 3 + 2);
    CHECK(board.footprints[0].position == Point{fromMm(11), fromMm(12)});
    CHECK(board.footprints[2].position == Point{fromMm(31), fromMm(12)});
    CHECK(board.footprints[3].position == Point{fromMm(40), fromMm(10)});
    CHECK(board.tracks[0].a == Point{fromMm(11.8), fromMm(12)});
    CHECK(board.tracks[1].a == Point{fromMm(21.8), fromMm(12)});
    // The inner one alone moves only itself.
    REQUIRE(board.moveGroup(inner, {fromMm(-1), 0}) == 2 + 1);
    CHECK(board.footprints[2].position == Point{fromMm(31), fromMm(12)});
    // Turned and flipped as one block.
    CHECK(board.rotateGroup(outer, board.footprints[0].position) == 3 + 2);
    CHECK(board.flipGroup(outer, board.footprints[0].position) == 3 + 2);
    CHECK(board.footprints[2].side == Side::Back);
    // Undone level by level: the outer level goes, the inner group stays.
    CHECK(board.ungroupLevel(outer) >= 2);
    CHECK(board.groupParents.empty());
    CHECK(board.footprints[0].group == inner);
    CHECK(board.footprints[2].group == 0);
    CHECK(board.tracks[1].group == 0);
    CHECK(board.tracks[0].group == inner);
}

TEST_CASE("An open group picks what is inside it, takes new groups into itself, and an inner level comes apart into it") {
    Board board;
    board.footprints = {test::chip("R1", 10, 10), test::chip("R2", 20, 10), test::chip("C1", 30, 10), test::chip("C2", 40, 10)};
    const int net = board.addNet("A");
    board.tracks.push_back({net, 0, {fromMm(10.8), fromMm(10)}, {fromMm(19.2), fromMm(10)}, fromMm(0.2)});
    const int inner = board.groupAround({0, 1});
    REQUIRE(board.groupCopper(inner) == 1);
    const int outer = board.groupAround({0, 2, 3});
    // Nothing open: the outermost group. Outer open: the group just inside it, or the footprint alone.
    CHECK(board.groupWithin(board.footprints[0].group, 0) == outer);
    CHECK(board.groupWithin(board.footprints[0].group, outer) == inner);
    CHECK(board.groupWithin(board.footprints[2].group, outer) == 0);
    CHECK(board.groupWithin(board.footprints[0].group, inner) == 0);
    CHECK(board.groupWithin(0, outer) == 0);
    // A group made while the outer one is open goes inside it.
    const int made = board.groupAround({2, 3}, outer);
    CHECK(board.groupParents.at(made) == outer);
    CHECK(board.footprints[2].group == made);
    CHECK(board.topGroup(made) == outer);
    CHECK(board.groupWithin(board.footprints[3].group, outer) == made);
    // The inner level undone: its footprints and track go to the outer group, not to none.
    CHECK(board.ungroupLevel(inner) == 3);
    CHECK(board.footprints[0].group == outer);
    CHECK(board.footprints[1].group == outer);
    CHECK(board.tracks[0].group == outer);
    CHECK(board.groupParents.count(inner) == 0);
    CHECK(board.groupParents.at(made) == outer);
}

TEST_CASE("Placeholders among other words of a footprint's text are filled in") {
    ctrlboard::core::Footprint part;
    part.reference = "Q3", part.value = "BC549B", part.fields["mpn"] = "BC549BTA";
    ctrlboard::core::FootprintGraphic text;
    const auto filled = [&](const char* words) { text.text = words; return ctrlboard::core::graphicText(part, text); };
    CHECK(filled("3x${VALUE}") == "3xBC549B");
    CHECK(filled("${REFERENCE}: ${mpn} (${VALUE})") == "Q3: BC549BTA (BC549B)");
    CHECK(filled("${SHEETNAME} 5${") == "${SHEETNAME} 5${");
    CHECK(filled("${VALUE}") == "BC549B");
}

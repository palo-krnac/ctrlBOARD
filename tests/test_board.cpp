#include <catch2/catch_test_macros.hpp>

#include "ctrlboard/core/Copper.h"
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

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "ctrlboard/drc/Drc.h"
#include "helpers.h"

using namespace ctrlboard::core;
using namespace ctrlboard;

namespace {

int count(const drc::Report& report, const std::string& type) {
    return static_cast<int>(std::count_if(report.violations.begin(), report.violations.end(),
                                          [&](const drc::Violation& v) { return v.type == type; }));
}

Board twoNets() {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 5, 10), test::chip("R2", 25, 10)};
    test::connect(board, "A", "R1", "1");
    test::connect(board, "A", "R2", "1");
    test::connect(board, "B", "R1", "2");
    test::connect(board, "B", "R2", "2");
    return board;
}

}  // namespace

TEST_CASE("An empty board with an outline is clean") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    REQUIRE(drc::check(board).clean());
}

TEST_CASE("Missing connections are reported") {
    const drc::Report report = drc::check(twoNets());
    REQUIRE(report.unconnected == 2);
    REQUIRE(count(report, "unconnected") == 2);
    REQUIRE(count(report, "clearance") == 0);
}

TEST_CASE("Copper of another net that is too close or touching is reported") {
    Board board = twoNets();
    const int b = board.findNet("B");
    // R1 pad 1 (net A) spans x 3.8 to 4.6 and y 9.55 to 10.45.
    // A track of net B 0.1 mm above it: closer than the 0.2 mm rule.
    board.tracks.push_back({b, 0, {fromMm(2), fromMm(10.675)}, {fromMm(4.2), fromMm(10.675)}, fromMm(0.25)});
    drc::Report report = drc::check(board);
    REQUIRE(count(report, "clearance") == 1);
    REQUIRE(count(report, "short") == 0);

    // The same track at exactly 0.2 mm passes.
    board.tracks.back().a.y = board.tracks.back().b.y = fromMm(10.775);
    REQUIRE(count(drc::check(board), "clearance") == 0);

    // Across the pad: a short circuit.
    board.tracks.back().a.y = board.tracks.back().b.y = fromMm(10);
    REQUIRE(count(drc::check(board), "short") == 1);

    // On the other layer it does not touch the surface-mount pad.
    board.tracks.back().layer = 1;
    report = drc::check(board);
    REQUIRE(count(report, "short") + count(report, "clearance") == 0);
}

TEST_CASE("Copper near or beyond the board edge, thin tracks and small drills are reported") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int net = board.addNet("A");
    board.tracks.push_back({net, 0, {fromMm(5), fromMm(0.3)}, {fromMm(10), fromMm(0.3)}, fromMm(0.25)});
    board.tracks.push_back({net, 0, {fromMm(35), fromMm(5)}, {fromMm(36), fromMm(5)}, fromMm(0.25)});
    board.tracks.push_back({net, 0, {fromMm(5), fromMm(10)}, {fromMm(10), fromMm(10)}, fromMm(0.05)});
    board.vias.push_back({net, {fromMm(15), fromMm(15)}, fromMm(0.4), fromMm(0.1)});
    const drc::Report report = drc::check(board);
    REQUIRE(count(report, "edge_clearance") == 1);
    REQUIRE(count(report, "outside_board") == 1);
    REQUIRE(count(report, "track_width") == 1);
    REQUIRE(count(report, "via_drill") == 1);
}

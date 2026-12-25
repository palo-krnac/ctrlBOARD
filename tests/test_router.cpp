#include <array>
#include <random>
#include <filesystem>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include <algorithm>
#include <numeric>
#include <map>
#include <string>

#include "ctrlboard/core/Copper.h"
#include "ctrlboard/drc/Drc.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/route/Bundle.h"
#include "ctrlboard/route/Follow.h"
#include "ctrlboard/route/Hand.h"
#include "ctrlboard/route/Router.h"
#include "ctrlboard/route/Walk.h"
#include "ctrlboard/route/Shove.h"
#include "ctrlboard/route/PairRoute.h"
#include "ctrlboard/route/Fanout.h"
#include "ctrlboard/io/Fabrication.h"
#include "ctrlboard/route/Tune.h"
#include "ctrlboard/core/Length.h"
#include "helpers.h"

using namespace ctrlboard::core;
using namespace ctrlboard;

namespace {

// Everything the router leaves behind must pass the design rule check.
void requireClean(const Board& board) {
    const drc::Report report = drc::check(board);
    for (const drc::Violation& violation : report.violations) {
        if (violation.type == "dangling_track") {
            continue;  // the tests lay loose tracks as walls on purpose
        }
        INFO(violation.type << ": " << violation.message);
        REQUIRE(false);
    }
}

std::string firstProblem(const Board& board) {
    const drc::Report report = drc::check(board);
    for (const drc::Violation& violation : report.violations) {
        if (violation.type != "unconnected" && violation.type != "dangling_track") {
            return violation.message;
        }
    }
    return {};
}

}  // namespace

// How many arcs a net has; checks that no two of its tracks that meet make a corner and that no arc is tighter than its width.
static int smoothMeander(const Board& board, int net) {
    int arcs = 0;
    for (const Track& one : board.tracks) {
        if (one.net != net) continue;
        TrackArc arc;
        if (trackArc(one, arc)) {
            ++arcs;
            CHECK(arc.radius >= static_cast<double>(one.width) / 2);
        }
        for (const Track& two : board.tracks) {
            if (two.net != net || !(one.b == two.a)) continue;
            const std::vector<Point> first = trackPoints(one), second = trackPoints(two);
            const Point a = first[first.size() - 2], b = first.back(), c = second[1];
            const double ux = static_cast<double>(b.x - a.x), uy = static_cast<double>(b.y - a.y), vx = static_cast<double>(c.x - b.x), vy = static_cast<double>(c.y - b.y);
            CHECK(std::abs(std::atan2(ux * vy - uy * vx, ux * vx + uy * vy)) * 180 / 3.14159265358979323846 < 16);
        }
    }
    return arcs;
}

TEST_CASE("Two pads are joined by a straight track") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 5, 10), test::chip("R2", 25, 10)};
    test::connect(board, "A", "R1", "2");
    test::connect(board, "A", "R2", "1");

    const route::Result result = route::autoroute(board);
    REQUIRE(result.routed == 1);
    REQUIRE(result.failed == 0);
    REQUIRE(board.vias.empty());
    // Pad to pad is 18.4 mm centre to centre; the track is no longer than that.
    REQUIRE(result.nets[0].lengthMm <= 18.41);
    requireClean(board);
}

TEST_CASE("Pads off the grid are reached at 45 or 90 degrees") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    // Pads that stand on no grid line, at different heights.
    board.footprints = {test::chip("R1", 5.137, 6.283), test::chip("R2", 24.911, 13.619), test::chip("R3", 14.377, 16.441)};
    test::connect(board, "A", "R1", "2");
    test::connect(board, "A", "R2", "1");
    test::connect(board, "B", "R1", "1");
    test::connect(board, "B", "R3", "1");
    const route::Result result = route::autoroute(board);
    REQUIRE(result.failed == 0);
    REQUIRE(board.tracks.size() >= 4);
    for (const Track& track : board.tracks) {
        const Coord dx = std::abs(track.b.x - track.a.x), dy = std::abs(track.b.y - track.a.y);
        INFO("track " << toMm(track.a.x) << "," << toMm(track.a.y) << " -> " << toMm(track.b.x) << "," << toMm(track.b.y));
        REQUIRE((dx == 0 || dy == 0 || dx == dy));
    }
    requireClean(board);
}

TEST_CASE("Nothing is added to a board that is already complete") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 5, 10), test::chip("R2", 25, 10)};
    test::connect(board, "A", "R1", "2");
    test::connect(board, "A", "R2", "1");
    route::autoroute(board);
    const std::size_t tracks = board.tracks.size();
    const route::Result again = route::autoroute(board);
    REQUIRE(board.tracks.size() == tracks);
    REQUIRE(again.failed == 0);
}

TEST_CASE("A net with several pads becomes one conductor") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    board.footprints = {test::chip("R1", 5, 5), test::chip("R2", 35, 5), test::chip("R3", 20, 25),
                        test::chip("R4", 5, 25, 90), test::chip("R5", 33.33, 17.77, 90)};
    for (const char* reference : {"R1", "R2", "R3", "R4", "R5"}) {
        test::connect(board, "GND", reference, "1");
        test::connect(board, std::string("N") + reference, reference, "2");
    }
    const route::Result result = route::autoroute(board);
    REQUIRE(result.routed == 1);  // only GND has more than one pad
    REQUIRE(findAirwires(board).empty());
    requireClean(board);
}

TEST_CASE("Crossing nets on two layers use vias and keep the rules") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(30));
    // Four nets through the middle of the board, two of them crossing the other two.
    board.footprints = {test::testPoint("A1", 3, 14), test::testPoint("A2", 27, 14),
                        test::testPoint("B1", 3, 16), test::testPoint("B2", 27, 16),
                        test::testPoint("C1", 14, 3), test::testPoint("C2", 14, 27),
                        test::testPoint("D1", 16, 3), test::testPoint("D2", 16, 27)};
    for (const char* net : {"A", "B", "C", "D"}) {
        test::connect(board, net, std::string(net) + "1", "1");
        test::connect(board, net, std::string(net) + "2", "1");
    }
    const route::Result result = route::autoroute(board);
    REQUIRE(result.failed == 0);
    REQUIRE(result.routed == 4);
    REQUIRE_FALSE(board.vias.empty());
    requireClean(board);

    // The router tells how far it is, and stops when told to: what is routed stays, the rest is reported.
    {
        Board again = board;
        again.tracks.clear();
        again.vias.clear();
        route::Options options;
        int calls = 0, all = 0;
        options.progress = [&](int done, int total) {
            ++calls;
            all = total;
            return done < 2;  // stop before the third net
        };
        const route::Result stopped = route::autoroute(again, options);
        REQUIRE(stopped.stopped);
        REQUIRE(all == 4);
        REQUIRE(calls == 3);
        REQUIRE(stopped.routed == 2);
        REQUIRE(stopped.failed == 2);
        REQUIRE(drc::check(again).errors() == stopped.failed);  // only the two open nets are left
    }

    // With a thick wall asked for between drilled holes the vias are laid that far apart.
    board.tracks.clear();
    board.vias.clear();
    board.rules.holeToHole = fromMm(1.5);
    const route::Result apart = route::autoroute(board);
    REQUIRE(apart.failed == 0);
    REQUIRE(board.vias.size() >= 2);
    requireClean(board);
    for (std::size_t i = 0; i < board.vias.size(); ++i) {
        for (std::size_t j = i + 1; j < board.vias.size(); ++j) {
            const double between = std::hypot(static_cast<double>(board.vias[i].position.x - board.vias[j].position.x),
                                              static_cast<double>(board.vias[i].position.y - board.vias[j].position.y));
            REQUIRE(between - static_cast<double>(board.vias[i].drill + board.vias[j].drill) / 2 >= 1.5e6 - 1);
        }
    }
}

TEST_CASE("On one layer a net walled in by another fails, says why and leaves nothing behind") {
    Board board;
    board.copperLayers = 1;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::testPoint("A1", 5, 10), test::testPoint("A2", 25, 10)};
    test::connect(board, "A", "A1", "1");
    test::connect(board, "A", "A2", "1");
    test::wall(board, 15, 0.5, 15, 19.5);  // from edge to edge

    const route::Result result = route::autoroute(board);
    REQUIRE(result.failed == 1);
    REQUIRE_FALSE(result.nets[0].routed);
    REQUIRE(result.nets[0].reason.find("A2.1") != std::string::npos);
    REQUIRE(board.tracks.size() == 1);  // the wall only
    REQUIRE(firstProblem(board).empty());

    // With a second layer the same net goes under the wall.
    board.copperLayers = 2;
    const route::Result twoLayers = route::autoroute(board);
    REQUIRE(twoLayers.failed == 0);
    REQUIRE(board.vias.size() == 2);
    requireClean(board);
}

TEST_CASE("A routed net is taken out and routed again when it blocks another") {
    Board board;
    board.copperLayers = 1;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    // A corridor one track wide along y = 10, with a pocket off its middle.
    test::wall(board, 10, 9.4, 30, 9.4);
    test::wall(board, 10, 10.6, 19, 10.6);
    test::wall(board, 21, 10.6, 30, 10.6);
    test::wall(board, 19, 10.6, 19, 13);
    test::wall(board, 21, 10.6, 21, 13);
    test::wall(board, 19, 13, 21, 13);
    // Net B is short and is routed first, straight through the corridor.
    // Net A starts in the pocket: the corridor is its only way out.
    board.footprints = {test::testPoint("B1", 8, 10), test::testPoint("B2", 32, 10),
                        test::testPoint("A1", 20, 12), test::testPoint("A2", 38, 28)};
    test::connect(board, "B", "B1", "1");
    test::connect(board, "B", "B2", "1");
    test::connect(board, "A", "A1", "1");
    test::connect(board, "A", "A2", "1");

    // Taken out and routed again one by one (without the negotiation that comes first by default).
    Board byRipUp = board;
    route::Options ripUp;
    ripUp.negotiateRounds = 0;
    const route::Result result = route::autoroute(byRipUp, ripUp);
    REQUIRE(result.failed == 0);
    REQUIRE(result.ripups >= 1);
    requireClean(byRipUp);

    // Negotiated: B first lies over A's way out at a small price, then gives way as overlapping gets dearer.
    const route::Result negotiated = route::autoroute(board);
    REQUIRE(negotiated.failed == 0);
    requireClean(board);
}

TEST_CASE("Tracks drawn by hand are kept and used") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::testPoint("A1", 5, 10), test::testPoint("A2", 25, 10)};
    test::connect(board, "A", "A1", "1");
    test::connect(board, "A", "A2", "1");
    const Track byHand = {board.findNet("A"), 0, {fromMm(5), fromMm(10)}, {fromMm(15.03), fromMm(12.07)}, fromMm(0.4)};
    board.tracks.push_back(byHand);

    const route::Result result = route::autoroute(board);
    REQUIRE(result.failed == 0);
    REQUIRE(board.tracks[0].b == byHand.b);
    REQUIRE(board.tracks[0].width == byHand.width);
    // The router carried on from the end of the hand-drawn track: about 10 mm more.
    REQUIRE(result.nets[0].lengthMm < 12);
    requireClean(board);
}

TEST_CASE("Wider nets and fine-pitch pads keep their clearance") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    // Eight pads 0.3 mm wide at 0.65 mm pitch, fanned out to test points.
    Footprint chip;
    chip.reference = "U1";
    chip.name = "FINE";
    chip.position = {fromMm(15), fromMm(6)};
    for (int i = 0; i < 8; ++i) {
        Pad pad;
        pad.name = std::to_string(i + 1);
        pad.offset = {fromMm(-2.275 + 0.65 * i), 0};
        pad.width = fromMm(0.3);
        pad.height = fromMm(1.2);
        chip.pads.push_back(pad);
    }
    board.footprints.push_back(chip);
    for (int i = 0; i < 8; ++i) {
        const std::string name = "T" + std::to_string(i + 1);
        board.footprints.push_back(test::testPoint(name, 4 + 3.1 * i, 15, 1.0));
        test::connect(board, "N" + std::to_string(i + 1), "U1", std::to_string(i + 1));
        test::connect(board, "N" + std::to_string(i + 1), name, "1");
    }
    board.nets[board.findNet("N1")].trackWidth = fromMm(0.5);

    const route::Result result = route::autoroute(board);
    for (const route::NetResult& net : result.nets) {
        INFO(board.nets[net.net].name << ": " << net.reason);
        REQUIRE(net.routed);
    }
    REQUIRE(std::any_of(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.width == fromMm(0.5); }));
    requireClean(board);
}

TEST_CASE("A wide net leaves a pad between close neighbours at the narrowest width") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    Footprint chip;
    chip.reference = "U1";
    chip.name = "FINE";
    chip.position = {fromMm(15), fromMm(6)};
    for (int i = 0; i < 8; ++i) {
        Pad pad;
        pad.name = std::to_string(i + 1);
        pad.offset = {fromMm(-2.275 + 0.65 * i), 0};
        pad.width = fromMm(0.3);
        pad.height = fromMm(1.2);
        chip.pads.push_back(pad);
    }
    board.footprints = {chip, test::testPoint("T1", 15, 15, 1.5)};
    // Every pad has a net of its own, so the neighbours are in the way; the fourth goes to the test point, 0.8 mm wide.
    for (int i = 0; i < 8; ++i) test::connect(board, "N" + std::to_string(i + 1), "U1", std::to_string(i + 1));
    test::connect(board, "N4", "T1", "1");
    board.nets[board.findNet("N4")].trackWidth = fromMm(0.8);

    const route::Result result = route::autoroute(board);
    REQUIRE(result.failed == 0);
    REQUIRE(result.routed == 1);
    // The way out of the row is narrow, the rest has the width of the net.
    REQUIRE(std::any_of(board.tracks.begin(), board.tracks.end(), [&](const Track& t) { return t.width == board.rules.minTrackWidth; }));
    REQUIRE(std::any_of(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.width == fromMm(0.8); }));
    requireClean(board);
}

TEST_CASE("A pour over a part of a layer leaves the rest of that layer to the signals") {
    // The front is walled across by a track of another net; the back has a ground pour over its left end only.
    // The signal must cross on the back; away from the pour that costs nothing extra.
    const auto build = [](bool wholeBoard) {
        Board board;
        board.setRectangularOutline(fromMm(40), fromMm(20));
        board.footprints = {test::chip("R1", 30, 4), test::chip("R2", 30, 16), test::chip("R3", 4, 3)};
        test::connect(board, "S", "R1", "1");
        test::connect(board, "S", "R2", "1");
        test::connect(board, "GND", "R3", "1");
        const int wall = board.addNet("WALL");
        board.tracks.push_back({wall, 0, {fromMm(1), fromMm(10)}, {fromMm(39), fromMm(10)}, fromMm(0.3)});
        Zone pour;
        pour.net = board.findNet("GND");
        pour.layer = board.copperLayers - 1;
        if (!wholeBoard) pour.outline = {{fromMm(1), fromMm(1)}, {fromMm(12), fromMm(1)}, {fromMm(12), fromMm(19)}, {fromMm(1), fromMm(19)}};
        board.zones.push_back(pour);
        return board;
    };
    Board part = build(false), whole = build(true);
    const route::Result first = route::autoroute(part), second = route::autoroute(whole);
    const auto lengthOf = [](const route::Result& result, const Board& board) {
        for (const route::NetResult& net : result.nets) {
            if (board.nets[net.net].name == "S") return net.routed ? net.lengthMm : -1.0;
        }
        return -1.0;
    };
    REQUIRE(lengthOf(first, part) > 0);
    REQUIRE(lengthOf(second, whole) > 0);
    // Both cross on the back near the parts; with the pour away from there the track on the back is not kept short.
    const auto onBack = [](const Board& board) {
        double sum = 0;
        for (const Track& track : board.tracks) {
            if (board.nets[track.net].name == "S" && track.layer == board.copperLayers - 1) sum += std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y)) / 1e6;
        }
        return sum;
    };
    REQUIRE(onBack(part) > 0);
    REQUIRE(onBack(whole) > 0);
    REQUIRE(lengthOf(first, part) <= lengthOf(second, whole) + 0.01);
    requireClean(part);
}

TEST_CASE("A layer for horizontal tracks carries the vertical ones at a price; a power layer is left alone") {
    // Two pads one above the other, far apart: the straight track is vertical.
    const auto build = [] {
        Board board;
        board.setRectangularOutline(fromMm(20), fromMm(40));
        board.footprints = {test::chip("R1", 10, 5), test::chip("R2", 10, 35)};
        test::connect(board, "S", "R1", "1");
        test::connect(board, "S", "R2", "1");
        return board;
    };
    const auto lengthOn = [](const Board& board, int layer) {
        double sum = 0;
        for (const Track& track : board.tracks) {
            if (track.layer == layer) sum += std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y)) / 1e6;
        }
        return sum;
    };
    Board plain = build();
    REQUIRE(route::autoroute(plain).routed == 1);
    REQUIRE(lengthOn(plain, 1) == 0);  // nothing sends it to the back
    // The front for horizontal tracks: the long vertical run goes to the back.
    Board crossed = build();
    crossed.rules.layerUse = {LayerUse::Horizontal, LayerUse::Vertical};
    REQUIRE(route::autoroute(crossed).routed == 1);
    REQUIRE(lengthOn(crossed, 1) > 20);
    REQUIRE(lengthOn(crossed, 0) < 5);
    requireClean(crossed);
    // The front for power: the signal leaves it.
    Board power = build();
    power.rules.layerUse = {LayerUse::Power, LayerUse::Any};
    REQUIRE(route::autoroute(power).routed == 1);
    REQUIRE(lengthOn(power, 1) > 20);
    // It comes back from the file.
    const std::string path = (std::filesystem::temp_directory_path() / "ctrlboard-layer-use.ctrlboard").string();
    io::saveBoard(crossed, path);
    REQUIRE(io::loadBoard(path).rules.layerUse == crossed.rules.layerUse);
}

TEST_CASE("A group of nets is brought to one length") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(30));
    const int a = board.addNet("D0"), b = board.addNet("D1"), c = board.addNet("D2"), none = board.addNet("D3");
    // 40, 36 and 30 mm, far enough apart for the bumps.
    board.tracks.push_back({a, 0, {fromMm(10), fromMm(5)}, {fromMm(50), fromMm(5)}, fromMm(0.2)});
    board.tracks.push_back({b, 0, {fromMm(10), fromMm(12)}, {fromMm(46), fromMm(12)}, fromMm(0.2)});
    board.tracks.push_back({c, 0, {fromMm(10), fromMm(20)}, {fromMm(40), fromMm(20)}, fromMm(0.2)});
    const route::MatchResult matched = route::matchLengths(board, {a, b, c, none});
    CHECK(matched.targetMm == 40);
    CHECK(matched.tuned == 2);
    CHECK(matched.failed == 1);  // the net without tracks
    CHECK(std::abs(netLength(board, a) - 40e6) < 10);  // the longest is left as it was
    CHECK(std::abs(netLength(board, b) - 40e6) < 10);
    CHECK(std::abs(netLength(board, c) - 40e6) < 10);
    REQUIRE(matched.nets.size() == 4);
    CHECK(matched.nets[0].bumps == 0);
    CHECK(matched.nets[2].bumps > 0);
    CHECK_FALSE(matched.nets[3].done);
    requireClean(board);
    // Asked again, all are within the tolerance: nothing is changed.
    const std::size_t tracks = board.tracks.size();
    CHECK(route::matchLengths(board, {a, b, c}).tuned == 0);
    CHECK(board.tracks.size() == tracks);
    // A target longer than all of them folds every one.
    CHECK(route::matchLengths(board, {a, b, c}, fromMm(0.1), fromMm(44)).tuned == 3);
    CHECK(std::abs(netLength(board, a) - 44e6) < 10);
}

TEST_CASE("The two tracks of a differential pair keep the gap the rules ask for") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(30));
    const int plus = board.addNet("USB_DP"), minus = board.addNet("USB_DM");
    board.tracks.push_back({plus, 0, {fromMm(10), fromMm(10)}, {fromMm(40), fromMm(10)}, fromMm(0.2)});
    board.tracks.push_back({minus, 0, {fromMm(10), fromMm(10.4)}, {fromMm(40), fromMm(10.4)}, fromMm(0.2)});  // 0.2 mm of gap
    const std::vector<DiffPair> pairs = findDiffPairs(board);
    REQUIRE(pairs.size() == 1);
    const auto off = [](const Board& which) {
        int count = 0;
        for (const drc::Violation& violation : drc::check(which).violations) count += violation.type == "diff_pair_gap";
        return count;
    };
    REQUIRE(off(board) == 0);  // no gap asked for
    board.rules.diffPairGap = fromMm(0.2);
    DiffPairCoupling coupling = diffPairCoupling(board, pairs[0], board.rules.diffPairGap);
    REQUIRE(coupling.coupled == 30e6);
    REQUIRE(coupling.off == 0);
    REQUIRE(off(board) == 0);
    // Within a tenth of the gap it is fine; further it is not.
    board.tracks[1].a.y = board.tracks[1].b.y = fromMm(10.415);
    REQUIRE(off(board) == 0);
    board.tracks[1].a.y = board.tracks[1].b.y = fromMm(10.5);  // 0.3 mm of gap
    coupling = diffPairCoupling(board, pairs[0], board.rules.diffPairGap);
    REQUIRE(coupling.off == 30e6);
    REQUIRE(std::abs(coupling.worst - 0.3e6) < 2);
    REQUIRE(coupling.at == Point{fromMm(25), fromMm(10)});
    const drc::Report report = drc::check(board);
    REQUIRE(off(board) == 1);
    for (const drc::Violation& violation : report.violations) {
        if (violation.type != "diff_pair_gap") continue;
        REQUIRE(violation.severity == Severity::Warning);
        REQUIRE(violation.message.find("USB") != std::string::npos);
        REQUIRE(std::abs(violation.actualMm - 0.3) < 1e-6);
        REQUIRE(violation.requiredMm == 0.2);
    }
    // Only a part of the way is off: the second half lies as asked.
    board.tracks[1].b.x = fromMm(25);
    board.tracks.push_back({minus, 0, {fromMm(25), fromMm(10.4)}, {fromMm(40), fromMm(10.4)}, fromMm(0.2)});
    coupling = diffPairCoupling(board, pairs[0], board.rules.diffPairGap);
    REQUIRE(coupling.coupled == 30e6);
    REQUIRE(coupling.off == 15e6);
    REQUIRE(off(board) == 1);
    // Far apart, across each other or on another layer the two do not run as a pair there: nothing to hold.
    Board apart = board;
    apart.tracks.resize(1);
    apart.tracks.push_back({minus, 0, {fromMm(10), fromMm(15)}, {fromMm(40), fromMm(15)}, fromMm(0.2)});
    REQUIRE(diffPairCoupling(apart, pairs[0], apart.rules.diffPairGap).coupled == 0);
    REQUIRE(off(apart) == 0);
    apart.tracks[1] = {minus, 0, {fromMm(20), fromMm(10.6)}, {fromMm(20), fromMm(20)}, fromMm(0.2)};
    REQUIRE(off(apart) == 0);
    apart.tracks[1] = {minus, 1, {fromMm(10), fromMm(10.5)}, {fromMm(40), fromMm(10.5)}, fromMm(0.2)};
    REQUIRE(off(apart) == 0);
    // Slanted at 45 degrees the gap is measured across the tracks.
    Board slanted;
    slanted.setRectangularOutline(fromMm(60), fromMm(60));
    const int sp = slanted.addNet("CLK_P"), sn = slanted.addNet("CLK_N");
    slanted.rules.diffPairGap = fromMm(0.2);
    slanted.tracks.push_back({sp, 0, {fromMm(10), fromMm(10)}, {fromMm(30), fromMm(30)}, fromMm(0.2)});
    const Coord step = static_cast<Coord>(std::llround(0.4e6 / std::sqrt(2.0)));  // 0.4 mm across
    slanted.tracks.push_back({sn, 0, {fromMm(10) + step, fromMm(10) - step}, {fromMm(30) + step, fromMm(30) - step}, fromMm(0.2)});
    REQUIRE(off(slanted) == 0);
    REQUIRE(diffPairCoupling(slanted, findDiffPairs(slanted)[0], slanted.rules.diffPairGap).coupled > 28e6);
    // The rule is kept in the file.
    REQUIRE(io::readBoard(io::writeBoard(board)).rules.diffPairGap == fromMm(0.2));
    REQUIRE(io::writeBoard(Board{}).find("diff_pair_gap") == std::string::npos);
}

TEST_CASE("Both tracks of a differential pair are folded together and stay side by side") {
    for (const route::Corners corners : {route::Corners::Square, route::Corners::Cut, route::Corners::Round}) {
        Board board;
        board.setRectangularOutline(fromMm(60), fromMm(30));
        board.rules.clearance = fromMm(0.15);
        board.rules.diffPairGap = fromMm(0.15);
        const int p = board.addNet("USB_P"), n = board.addNet("USB_N"), gnd = board.addNet("GND");
        const Coord width = fromMm(0.2);
        board.tracks.push_back({p, 0, {fromMm(5), fromMm(10)}, {fromMm(10), fromMm(10)}, width});    // 0: before
        board.tracks.push_back({p, 0, {fromMm(10), fromMm(10)}, {fromMm(50), fromMm(10)}, width});   // 1
        board.tracks.push_back({n, 0, {fromMm(50), fromMm(10.35)}, {fromMm(10), fromMm(10.35)}, width});   // 2: the other way round
        // Something of another net just below the pair: the meander goes up.
        board.tracks.push_back({gnd, 0, {fromMm(5), fromMm(9.4)}, {fromMm(55), fromMm(9.4)}, width});
        const double p0 = netLength(board, p), n0 = netLength(board, n);
        const double before = (p0 + n0) / 2;
        const route::TuneResult tuned = route::tunePairLength(board, 1, static_cast<Coord>(std::llround(before + 6e6)), fromMm(1.5), 0, corners);
        INFO(tuned.reason);
        REQUIRE(tuned.done);
        REQUIRE(std::abs(tuned.lengthMm * 1e6 - (before + 6e6)) < 0.02e6);
        // Each net grew by the same.
        REQUIRE(std::abs((netLength(board, p) - p0) - (netLength(board, n) - n0)) < 0.02e6);
        // Side by side all along the meander, at the gap; nothing breaks a rule.
        const DiffPair pair = findDiffPairs(board).at(0);
        const DiffPairCoupling coupling = diffPairCoupling(board, pair, fromMm(0.15));
        REQUIRE(coupling.off < 0.05e6);
        // Apart only on the piece before the pair meets (5 mm) and where the outer track rounds a corner of a bump.
        REQUIRE(diffPairUncoupled(board, pair, fromMm(0.45)).length <= 5e6 + tuned.bumps * 4 * 0.35e6 + 0.1e6);
        for (const drc::Violation& violation : drc::check(board).violations) {
            REQUIRE(violation.type != "clearance");
            REQUIRE(violation.type != "short");
        }
        // Each net is still one line: two loose ends.
        for (const int net : {p, n}) {
            std::map<std::pair<Coord, Coord>, int> ends;
            for (const Track& track : board.tracks) {
                if (track.net != net) continue;
                ++ends[{track.a.x, track.a.y}];
                ++ends[{track.b.x, track.b.y}];
            }
            REQUIRE(std::count_if(ends.begin(), ends.end(), [](const auto& end) { return end.second == 1; }) == 2);
        }
        // Round ones: both tracks turn without a corner, round the same centres.
        if (corners == route::Corners::Round) {
            CHECK(smoothMeander(board, p) == 4 * tuned.bumps);
            CHECK(smoothMeander(board, n) == 4 * tuned.bumps);
            CHECK(diffPairUncoupled(board, pair, fromMm(0.2)).length < 5.02e6);   // only before the pair meets
            // A little longer: a wave both can follow.
            Board wave = board;
            wave.tracks.resize(0);
            wave.tracks.push_back({p, 0, {fromMm(10), fromMm(10)}, {fromMm(50), fromMm(10)}, width});
            wave.tracks.push_back({n, 0, {fromMm(10), fromMm(10.35)}, {fromMm(50), fromMm(10.35)}, width});
            const route::TuneResult gentle = route::tunePairLength(wave, 0, fromMm(40.05));
            INFO(gentle.reason);
            REQUIRE(gentle.done);
            CHECK(std::abs(netLength(wave, p) - 40.05e6) < 100);
            CHECK(std::abs(netLength(wave, n) - 40.05e6) < 100);
            CHECK(diffPairUncoupled(wave, pair, fromMm(0.2)).length < 1e4);
            CHECK(smoothMeander(wave, p) == 3);
        }
        // Up, away from GND.
        for (const Track& track : board.tracks) {
            if (track.net == p || track.net == n) REQUIRE(std::min(track.a.y, track.b.y) >= fromMm(9.9));
        }
    }
    // What cannot be: no pair, no partner beside, too short a stretch.
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(30));
    const int p = board.addNet("USB_P"), n = board.addNet("USB_N"), other = board.addNet("SIG");
    board.tracks.push_back({other, 0, {fromMm(10), fromMm(20)}, {fromMm(50), fromMm(20)}, fromMm(0.2)});
    REQUIRE_FALSE(route::tunePairLength(board, 0, fromMm(100)).done);
    board.tracks.push_back({p, 0, {fromMm(10), fromMm(10)}, {fromMm(14), fromMm(10)}, fromMm(0.2)});
    REQUIRE(route::tunePairLength(board, 1, fromMm(100)).reason.find("beside") != std::string::npos);
    board.tracks.push_back({n, 0, {fromMm(10), fromMm(10.35)}, {fromMm(14), fromMm(10.35)}, fromMm(0.2)});
    REQUIRE(route::tunePairLength(board, 1, fromMm(30)).reason.find("too short") != std::string::npos);
    REQUIRE(route::tunePairLength(board, 1, fromMm(2)).reason.find("as long") != std::string::npos);
}

TEST_CASE("What one track cannot hold is folded into several tracks of the net") {
    Board board;
    board.setRectangularOutline(fromMm(80), fromMm(60));
    const int a = board.addNet("LONG"), b = board.addNet("SHORT");
    board.tracks.push_back({a, 0, {fromMm(10), fromMm(5)}, {fromMm(70), fromMm(5)}, fromMm(0.2)});  // 60 mm, the length to reach
    // An L of two legs of 12 mm: 24 mm, 36 mm short. One leg holds about 9 bumps of 1.5 mm, some 26 mm.
    board.tracks.push_back({b, 0, {fromMm(20), fromMm(20)}, {fromMm(32), fromMm(20)}, fromMm(0.2)});
    board.tracks.push_back({b, 0, {fromMm(32), fromMm(20)}, {fromMm(32), fromMm(32)}, fromMm(0.2)});
    {
        // Alone, neither leg can take it.
        Board alone = board;
        REQUIRE_FALSE(route::tuneLength(alone, 1, fromMm(60), fromMm(1.5), 0, route::Corners::Cut).done);
        REQUIRE_FALSE(route::tuneLength(alone, 2, fromMm(60), fromMm(1.5), 0, route::Corners::Cut).done);
    }
    const route::MatchResult matched = route::matchLengths(board, {a, b});
    REQUIRE(matched.targetMm == 60);
    REQUIRE(matched.tuned == 1);
    REQUIRE(matched.failed == 0);
    REQUIRE(matched.nets[1].done);
    REQUIRE(matched.nets[1].bumps > 9);  // more than one leg holds
    REQUIRE(std::abs(netLength(board, b) - 60e6) <= fromMm(0.1));
    REQUIRE(std::abs(matched.nets[1].lengthMm - 60.0) <= 0.1);
    requireClean(board);
    // The meander does not touch itself: tracks of the net that do not meet end to end keep the clearance,
    // so there is no way round a bump.
    {
        std::vector<Track> own;
        for (const Track& track : board.tracks) {
            if (track.net == b) own.push_back(track);
        }
        for (std::size_t i = 0; i < own.size(); ++i) {
            for (std::size_t j = i + 1; j < own.size(); ++j) {
                if (own[i].a == own[j].a || own[i].a == own[j].b || own[i].b == own[j].a || own[i].b == own[j].b) continue;
                const double apart = distance(Shape::capsule(toVec(own[i].a), toVec(own[i].b), own[i].width / 2.0), Shape::capsule(toVec(own[j].a), toVec(own[j].b), own[j].width / 2.0));
                REQUIRE(apart >= static_cast<double>(board.clearanceOf(b)) - 1);
            }
        }
    }
    // Both legs carry bumps: there are tracks of the net off the line of each.
    bool offFirst = false, offSecond = false;
    for (const Track& track : board.tracks) {
        if (track.net != b) continue;
        offFirst = offFirst || (track.a.x < fromMm(31) && track.a.y != fromMm(20));
        offSecond = offSecond || (track.a.y > fromMm(21) && track.a.x != fromMm(32));
    }
    REQUIRE(offFirst);
    REQUIRE(offSecond);
    // The ends of the net are where they were.
    REQUIRE(std::any_of(board.tracks.begin(), board.tracks.end(), [&](const Track& t) { return t.net == b && t.a == Point{fromMm(20), fromMm(20)}; }));
    REQUIRE(std::any_of(board.tracks.begin(), board.tracks.end(), [&](const Track& t) { return t.net == b && t.b == Point{fromMm(32), fromMm(32)}; }));

    // Too much for all of its tracks together: nothing is changed.
    Board small;
    small.setRectangularOutline(fromMm(80), fromMm(60));
    const int c = small.addNet("LONG"), d = small.addNet("TINY");
    small.tracks.push_back({c, 0, {fromMm(10), fromMm(5)}, {fromMm(70), fromMm(5)}, fromMm(0.2)});
    small.tracks.push_back({d, 0, {fromMm(20), fromMm(20)}, {fromMm(24), fromMm(20)}, fromMm(0.2)});
    small.tracks.push_back({d, 0, {fromMm(24), fromMm(20)}, {fromMm(24), fromMm(24)}, fromMm(0.2)});
    const std::size_t tracks = small.tracks.size();
    const route::MatchResult none = route::matchLengths(small, {c, d});
    REQUIRE(none.failed == 1);
    REQUIRE_FALSE(none.nets[1].done);
    REQUIRE_FALSE(none.nets[1].reason.empty());
    REQUIRE(small.tracks.size() == tracks);
    REQUIRE(netLength(small, d) == 8e6);
}

TEST_CASE("A length group is kept with the board, checked by the rules and tuned by its name") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(30));
    const int a = board.addNet("D0"), b = board.addNet("D1"), c = board.addNet("D2");
    board.addNet("D3");   // of the group, not routed yet
    board.addNet("CLK");  // not of the group
    board.tracks.push_back({a, 0, {fromMm(10), fromMm(5)}, {fromMm(50), fromMm(5)}, fromMm(0.2)});    // 40 mm
    board.tracks.push_back({b, 0, {fromMm(10), fromMm(12)}, {fromMm(46), fromMm(12)}, fromMm(0.2)});  // 36 mm
    board.tracks.push_back({c, 0, {fromMm(10), fromMm(20)}, {fromMm(40), fromMm(20)}, fromMm(0.2)});  // 30 mm
    const auto off = [](const Board& which) {
        int count = 0;
        for (const drc::Violation& violation : drc::check(which).violations) count += violation.type == "length_group";
        return count;
    };
    REQUIRE(off(board) == 0);  // no group, nothing to hold

    Board::LengthGroup group;
    group.name = "DATA";
    group.nets = {"D*"};
    board.lengthGroups = {group};
    REQUIRE(board.findLengthGroup("DATA") == 0);
    REQUIRE(board.findLengthGroup("data") == -1);
    REQUIRE(lengthGroupNets(board, group).size() == 4);  // D0 to D3, not CLK
    const LengthGroupState state = lengthGroupState(board, group);
    REQUIRE(state.nets.size() == 3);  // the routed ones
    REQUIRE(state.reference == 40e6);
    REQUIRE(state.off == 2);
    // The check names each net that is off and by how much.
    const drc::Report report = drc::check(board);
    REQUIRE(off(board) == 2);
    for (const drc::Violation& violation : report.violations) {
        if (violation.type != "length_group") continue;
        REQUIRE(violation.severity == Severity::Warning);
        REQUIRE(violation.message.find("DATA") != std::string::npos);
        REQUIRE((violation.actualMm == 4.0 || violation.actualMm == 10.0));
        REQUIRE(violation.requiredMm == 0.1);
    }
    // A wider tolerance lets the nearer one pass.
    board.lengthGroups[0].tolerance = fromMm(5);
    REQUIRE(off(board) == 1);
    board.lengthGroups[0].tolerance = fromMm(0.1);
    // A target of its own: all three are off it.
    board.lengthGroups[0].target = fromMm(44);
    REQUIRE(lengthGroupState(board, board.lengthGroups[0]).reference == 44e6);
    REQUIRE(off(board) == 3);
    board.lengthGroups[0].target = 0;

    // It comes back from the file as it was written.
    board.lengthGroups.push_back({"CLOCK", {"CLK"}, fromMm(0.25), fromMm(12)});
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.lengthGroups.size() == 2);
    REQUIRE(loaded.lengthGroups[0].name == "DATA");
    REQUIRE(loaded.lengthGroups[0].nets == std::vector<std::string>{"D*"});
    REQUIRE(loaded.lengthGroups[0].tolerance == fromMm(0.1));
    REQUIRE(loaded.lengthGroups[0].target == 0);
    REQUIRE(loaded.lengthGroups[1].target == fromMm(12));
    REQUIRE(loaded.lengthGroups[1].tolerance == fromMm(0.25));
    REQUIRE(io::writeBoard(Board{}).find("length_groups") == std::string::npos);

    // Tuned by the nets and the tolerance of the group, the check is quiet.
    const route::MatchResult matched = route::matchLengths(board, lengthGroupNets(board, board.lengthGroups[0]), board.lengthGroups[0].tolerance, board.lengthGroups[0].target);
    REQUIRE(matched.tuned == 2);
    REQUIRE(off(board) == 0);
    REQUIRE(lengthGroupState(board, board.lengthGroups[0]).off == 0);
}

TEST_CASE("A grid too fine for the board is refused") {
    Board board;
    board.setRectangularOutline(fromMm(400), fromMm(400));
    route::Options options;
    options.grid = fromMm(0.02);
    REQUIRE_THROWS(route::autoroute(board, options));
}

TEST_CASE("A track drawn by hand finds its way around what is in its way") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int a = board.addNet("A"), b = board.addNet("B");
    // A track of another net stands across the straight way from left to right.
    board.tracks.push_back({b, 0, {fromMm(15), fromMm(6)}, {fromMm(15), fromMm(14)}, fromMm(0.3)});
    const Point from = {fromMm(5), fromMm(10)}, to = {fromMm(25), fromMm(10)};
    CHECK_FALSE(route::trackIsClear(board, a, 0, from, to));
    CHECK(route::trackIsClear(board, a, 1, from, to));        // nothing in the way on the back
    CHECK(route::trackIsClear(board, b, 0, from, to));        // a track may cross copper of its own net

    const std::vector<Point> path = route::walkAround(board, a, 0, from, to);
    REQUIRE(path.size() >= 4);
    CHECK(path.front() == from);
    CHECK(path.back() == to);
    for (std::size_t i = 1; i < path.size(); ++i) {
        // Level, upright or at 45 degrees, and within the rules.
        const Coord dx = std::abs(path[i].x - path[i - 1].x), dy = std::abs(path[i].y - path[i - 1].y);
        CHECK((dx == 0 || dy == 0 || dx == dy));
        CHECK(route::trackIsClear(board, a, 0, path[i - 1], path[i]));
        board.tracks.push_back({a, 0, path[i - 1], path[i], board.trackWidthOf(a)});
    }
    // The design rule check agrees.
    for (const drc::Violation& violation : drc::check(board).violations) {
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
    }
    // Walled in on every side there is no way.
    Board shut;
    shut.setRectangularOutline(fromMm(30), fromMm(20));
    const int c = shut.addNet("C"), d = shut.addNet("D");
    shut.tracks.push_back({d, 0, {fromMm(15), fromMm(-5)}, {fromMm(15), fromMm(25)}, fromMm(0.3)});
    CHECK(route::walkAround(shut, c, 0, from, to).empty());
}

TEST_CASE("A track under the mouse runs along the eight directions to its very end", "[hand]") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    const int a = board.addNet("A"), b = board.addNet("B");
    const Point from = {fromMm(5), fromMm(5)};
    const auto even = [](const std::vector<Point>& way) {
        for (std::size_t i = 1; i < way.size(); ++i) {
            if (!route::alongEight(way[i - 1], way[i])) return false;
        }
        return true;
    };
    // Any end, however odd: a straight and a slanted piece, exactly to it, the hand saying which is first.
    route::HandOptions options;
    options.posture = route::Posture::Straight;
    const Point odd = {17'123'457, 9'876'543};
    route::HandWay way = route::handWay(board, a, 0, from, odd, options);
    REQUIRE(way.points.size() == 3);
    CHECK(way.clear);
    CHECK(way.points.back() == odd);
    CHECK(way.points[1].y == from.y);
    CHECK(even(way.points));
    options.posture = route::Posture::Diagonal;
    way = route::handWay(board, a, 0, from, odd, options);
    REQUIRE(way.points.size() == 3);
    CHECK(way.points[1].x - from.x == way.points[1].y - from.y);
    CHECK(way.points[2].y == way.points[1].y);
    // No sharp corner with the piece before, whatever the posture says.
    options.before = {0, -1};
    way = route::handWay(board, a, 0, from, odd, options);
    CHECK(way.points[1].y == from.y);
    // On to a pad that lies level: the last piece runs along it.
    route::HandOptions pad;
    pad.posture = route::Posture::Straight;
    pad.landing = pad.padAtEnd = true;
    pad.endAxis = {1, 0};
    pad.endHalf = 750'000;
    way = route::handWay(board, a, 0, from, odd, pad);
    REQUIRE(way.points.size() == 4);
    CHECK(way.points[2].y == odd.y);
    CHECK(odd.x - way.points[2].x == 1'000'000);
    CHECK(even(way.points));
    // A pad that stands upright is reached from below.
    pad.endAxis = {0, 1};
    way = route::handWay(board, a, 0, from, odd, pad);
    CHECK(way.points[way.points.size() - 2].x == odd.x);
    CHECK(even(way.points));

    // Something on the straight piece: the other posture; asked for by key the wanted one still gives way to the rules.
    board.tracks.push_back({b, 0, {fromMm(9), fromMm(4)}, {fromMm(9), fromMm(6)}, fromMm(0.3)});
    route::HandOptions free;
    free.posture = route::Posture::Straight;
    way = route::handWay(board, a, 0, from, {fromMm(20), fromMm(10)}, free);
    CHECK(way.clear);
    CHECK(way.points[1].y > from.y);
    // A wall: around it with few corners, along the eight directions, ending exactly at an odd place.
    board.tracks.push_back({b, 0, {fromMm(15), fromMm(2)}, {fromMm(15), fromMm(20)}, fromMm(0.3)});
    free.walk = true;
    way = route::handWay(board, a, 0, from, {25'123'456, 5'054'321}, free);
    CHECK(way.clear);
    CHECK(way.points.back() == Point{25'123'456, 5'054'321});
    CHECK(even(way.points));
    CHECK(way.points.size() <= 7);
    for (std::size_t i = 1; i < way.points.size(); ++i) CHECK(route::trackIsClear(board, a, 0, way.points[i - 1], way.points[i]));
    // The mouse on the wall itself: up to it, as near as the rules let.
    way = route::handWay(board, a, 0, from, {fromMm(15), fromMm(12)}, free);
    CHECK(way.clear);
    CHECK(way.points.back().x < fromMm(15));
    CHECK(way.points.back().x > fromMm(14));
}

namespace {
// A row of pads of the nets, `step` apart (nm) along x or y.
Footprint padRow(const std::string& reference, const std::vector<int>& nets, Point at, Point step, Coord w, Coord h) {
    Footprint part;
    part.reference = reference;
    part.position = at;
    for (std::size_t i = 0; i < nets.size(); ++i) {
        Pad pad;
        pad.name = std::to_string(i + 1);
        pad.offset = {step.x * static_cast<Coord>(i), step.y * static_cast<Coord>(i)};
        pad.width = w;
        pad.height = h;
        pad.net = nets[i];
        part.pads.push_back(pad);
    }
    return part;
}
}  // namespace

TEST_CASE("Several tracks are drawn at once: together from their pads, side by side, open again on to the pads", "[bundle]") {
    Board board;
    board.setRectangularOutline(fromMm(80), fromMm(60));
    board.rules.clearance = fromMm(0.15);
    board.rules.trackWidth = fromMm(0.15);
    std::vector<int> nets;
    for (int i = 0; i < 8; ++i) nets.push_back(board.addNet("D" + std::to_string(i)));
    const auto rules = [&](const Board& b) {
        for (const drc::Violation& v : drc::check(b).violations) {
            INFO(v.message);
            CHECK(v.type != "clearance");
            CHECK(v.type != "short");
        }
    };
    const auto lay = [](Board& b, const route::BundleWay& way, const std::vector<route::BundleLane>& lanes, int layer) {
        for (std::size_t i = 0; i < way.ways.size(); ++i) {
            for (std::size_t k = 1; k < way.ways[i].size(); ++k) b.tracks.push_back({lanes[i].net, layer, way.ways[i][k - 1], way.ways[i][k], b.trackWidthOn(lanes[i].net, layer)});
        }
    };
    // Pads finer and coarser than the tracks need, level and upright rows; the other row in each place around it.
    for (const Coord pitch : {fromMm(0.4), fromMm(0.65), fromMm(1.27)}) {
        struct Where { Point at, step; Coord w, h; bool turned; };
        std::vector<int> back(nets.rbegin(), nets.rend());
        const std::vector<Where> places = {
            {{fromMm(20), fromMm(45)}, {pitch, 0}, fromMm(0.22), fromMm(1.4), false},   // above: the same order
            {{fromMm(45), fromMm(50)}, {pitch, 0}, fromMm(0.22), fromMm(1.4), false},   // above and to the side
            {{fromMm(60), fromMm(30)}, {0, -pitch}, fromMm(1.4), fromMm(0.22), false},  // to the right, upright
        };
        for (const Where& place : places) {
            Board b = board;
            b.footprints.push_back(padRow("U1", nets, {fromMm(20), fromMm(10)}, {pitch, 0}, fromMm(0.22), fromMm(1.4)));
            b.footprints.push_back(padRow("U2", nets, place.at, place.step, place.w, place.h));
            std::vector<route::BundleLane> lanes;
            for (std::size_t i = 0; i < nets.size(); ++i) {
                lanes.push_back({nets[i], {padPosition(b.footprints[0], b.footprints[0].pads[i]), 700'000}, route::BundleEnd{padPosition(b.footprints[1], b.footprints[1].pads[i]), 700'000}});
            }
            route::BundleOptions options;
            options.posture = route::Posture::Straight;
            const route::BundleWay way = route::bundleWay(b, 0, lanes, {}, options);
            INFO("pitch " << pitch << " at " << place.at.x << " " << place.at.y << " " << way.reason);
            REQUIRE(way.ok);
            REQUIRE(way.clear);
            for (std::size_t i = 0; i < lanes.size(); ++i) {
                CHECK(way.ways[i].front() == lanes[i].start.at);
                CHECK(way.ways[i].back() == lanes[i].end->at);
                for (std::size_t k = 1; k < way.ways[i].size(); ++k) CHECK(route::alongEight(way.ways[i][k - 1], way.ways[i][k]));
            }
            lay(b, way, lanes, 0);
            rules(b);
            CHECK(findAirwires(b).empty());
        }
    }
    // The other row in the other order: said, not crossed.
    Board b = board;
    b.footprints.push_back(padRow("U1", nets, {fromMm(20), fromMm(10)}, {fromMm(0.65), 0}, fromMm(0.3), fromMm(1.4)));
    std::vector<route::BundleLane> lanes;
    for (std::size_t i = 0; i < nets.size(); ++i) lanes.push_back({nets[i], {padPosition(b.footprints[0], b.footprints[0].pads[i]), 700'000}, {}});
    std::vector<route::BundleLane> crossed = lanes;
    for (std::size_t i = 0; i < nets.size(); ++i) crossed[i].end = route::BundleEnd{{fromMm(40) - static_cast<Coord>(i) * fromMm(0.65), fromMm(50)}, 700'000};
    CHECK_FALSE(route::bundleWay(b, 0, crossed, {}, {}).ok);
    CHECK(route::bundleWay(b, 0, crossed, {}, {}).reason == "crossed");

    // To the mouse, then on from there round a corner; a wider spacing; vias for all, and on on the back.
    route::BundleWay way = route::bundleWay(b, 0, lanes, {fromMm(35), fromMm(25)}, {});
    REQUIRE(way.clear);
    lay(b, way, lanes, 0);
    rules(b);
    for (std::size_t i = 0; i < lanes.size(); ++i) lanes[i].start = {way.ways[i].back(), 0};
    route::BundleOptions on;
    on.leave = way.last;
    on.spacing = fromMm(0.2);
    way = route::bundleWay(b, 0, lanes, {fromMm(50), fromMm(40)}, on);
    REQUIRE(way.clear);
    std::vector<route::BundleLane> toVias = lanes, there = lanes;
    for (std::size_t i = 0; i < lanes.size(); ++i) there[i].start = {way.ways[i].back(), 0};
    const std::vector<route::BundleEnd> vias = route::bundleVias(b, there, {fromMm(55), fromMm(40)}, way.last);
    for (std::size_t i = 0; i < lanes.size(); ++i) toVias[i].end = vias[i];
    way = route::bundleWay(b, 0, toVias, {}, on);
    REQUIRE(way.clear);
    lay(b, way, toVias, 0);
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        const auto [size, drill] = b.viaSizeAt(lanes[i].net, vias[i].at);
        b.vias.push_back({lanes[i].net, vias[i].at, size, drill});
        lanes[i].start = vias[i];
    }
    rules(b);
    way = route::bundleWay(b, b.copperLayers - 1, lanes, {fromMm(70), fromMm(20)}, {});
    REQUIRE(way.clear);
    lay(b, way, lanes, b.copperLayers - 1);
    rules(b);

    // Something in the way: around it, all together.
    Board blocked = board;
    const int other = blocked.addNet("X");
    blocked.footprints.push_back(padRow("U1", nets, {fromMm(20), fromMm(10)}, {fromMm(0.65), 0}, fromMm(0.3), fromMm(1.4)));
    blocked.footprints.push_back(padRow("X1", {other}, {fromMm(22), fromMm(25)}, {0, 0}, fromMm(6), fromMm(6)));
    lanes.clear();
    for (std::size_t i = 0; i < nets.size(); ++i) lanes.push_back({nets[i], {padPosition(blocked.footprints[0], blocked.footprints[0].pads[i]), 700'000}, {}});
    CHECK_FALSE(route::bundleWay(blocked, 0, lanes, {fromMm(22.275), fromMm(45)}, {}).clear);
    route::BundleOptions walking;
    walking.walk = true;
    way = route::bundleWay(blocked, 0, lanes, {fromMm(22.275), fromMm(45)}, walking);
    REQUIRE(way.clear);
    lay(blocked, way, lanes, 0);
    rules(blocked);
}

TEST_CASE("Tracks drawn at once keep the rules wherever the mouse or the pads are", "[bundle]") {
    std::uint32_t seed = 7;
    const auto next = [&](int low, int high) {
        seed = seed * 1664525u + 1013904223u;
        return low + static_cast<int>((seed >> 8) % static_cast<std::uint32_t>(high - low + 1));
    };
    int clear = 0;
    for (int round = 0; round < 400; ++round) {
        Board b;
        b.setRectangularOutline(fromMm(80), fromMm(80));
        b.rules.clearance = fromMm(0.05 * next(2, 5));
        b.rules.trackWidth = fromMm(0.05 * next(2, 6));
        std::vector<int> nets;
        for (int i = 0; i < next(2, 9); ++i) nets.push_back(b.addNet("D" + std::to_string(i)));
        const Coord p0 = fromMm(0.05 * next(12, 40)), p1 = fromMm(0.05 * next(12, 40));
        const bool upright = next(0, 1), turned = next(0, 1);
        b.footprints.push_back(padRow("U1", nets, {fromMm(40), fromMm(40)}, upright ? Point{0, p0} : Point{p0, 0}, fromMm(upright ? 1.4 : 0.35), fromMm(upright ? 0.35 : 1.4)));
        std::vector<route::BundleLane> lanes;
        for (std::size_t i = 0; i < nets.size(); ++i) lanes.push_back({nets[i], {padPosition(b.footprints[0], b.footprints[0].pads[i]), 700'000}, {}});
        const Point at{fromMm(next(5, 75)) + next(0, 999'999), fromMm(next(5, 75)) + next(0, 999'999)};
        if (round % 2) {
            const bool stands = next(0, 1);
            b.footprints.push_back(padRow("U2", nets, at, stands ? Point{0, turned ? -p1 : p1} : Point{turned ? -p1 : p1, 0}, fromMm(stands ? 1.4 : 0.35), fromMm(stands ? 0.35 : 1.4)));
            for (std::size_t i = 0; i < nets.size(); ++i) lanes[i].end = route::BundleEnd{padPosition(b.footprints[1], b.footprints[1].pads[i]), 700'000};
        }
        route::BundleOptions options;
        options.posture = next(0, 1) ? route::Posture::Straight : route::Posture::Diagonal;
        options.spacing = fromMm(0.05 * next(0, 4));
        options.walk = next(0, 1);
        const route::BundleWay way = route::bundleWay(b, 0, lanes, at, options);
        if (!way.clear) continue;
        ++clear;
        for (std::size_t i = 0; i < way.ways.size(); ++i) {
            for (std::size_t k = 1; k < way.ways[i].size(); ++k) {
                const Point u = way.ways[i][k - 1], v = way.ways[i][k];
                const Coord dx = std::abs(u.x - v.x), dy = std::abs(u.y - v.y);
                CHECK((dx <= 2 || dy <= 2 || std::abs(dx - dy) <= 2));
                b.tracks.push_back({nets[i], 0, u, v, b.rules.trackWidth});
            }
        }
        for (const drc::Violation& v : drc::check(b).violations) {
            INFO("round " << round << ": " << v.message);
            CHECK(v.type != "clearance");
            CHECK(v.type != "short");
        }
    }
    CHECK(clear > 200);
}

TEST_CASE("Tracks come out of several rows of pads together, as from a ball grid", "[bundle]") {
    for (const bool across : {false, true}) {
        Board b;
        b.setRectangularOutline(fromMm(60), fromMm(50));
        b.rules.clearance = fromMm(0.1);
        b.rules.trackWidth = fromMm(0.1);
        std::vector<int> nets;
        for (int i = 0; i < 12; ++i) nets.push_back(b.addNet("A" + std::to_string(i)));
        // Three rows of four balls 1 mm apart, a net each, and a row of pads: the front row's nets between the others.
        Footprint grid;
        grid.reference = "U1";
        grid.position = {fromMm(10), fromMm(20)};
        for (int i = 0; i < 12; ++i) {
            Pad ball;
            ball.name = std::to_string(i + 1);
            ball.shape = PadShape::Circle;
            ball.width = ball.height = fromMm(0.4);
            ball.offset = across ? Point{fromMm(i / 4), fromMm(i % 4)} : Point{fromMm(i % 4), fromMm(i / 4)};
            ball.net = nets[static_cast<std::size_t>(i)];
            grid.pads.push_back(ball);
        }
        b.footprints.push_back(grid);
        std::vector<route::BundleLane> lanes;
        for (std::size_t i = 0; i < nets.size(); ++i) lanes.push_back({nets[i], {padPosition(b.footprints[0], b.footprints[0].pads[i]), 200'000}, {}});
        const Point to = across ? Point{fromMm(35), fromMm(22)} : Point{fromMm(12), fromMm(42)};
        const route::BundleWay way = route::bundleWay(b, 0, lanes, to, {});
        REQUIRE(way.ok);
        REQUIRE(way.clear);
        for (std::size_t i = 0; i < lanes.size(); ++i) {
            for (std::size_t k = 1; k < way.ways[i].size(); ++k) b.tracks.push_back({nets[i], 0, way.ways[i][k - 1], way.ways[i][k], b.rules.trackWidth});
        }
        for (const drc::Violation& v : drc::check(b).violations) {
            INFO(v.message);
            CHECK(v.type != "clearance");
            CHECK(v.type != "short");
        }
    }
}

TEST_CASE("A track is laid beside another one, round its corners and arcs, and along the edge of the board", "[follow]") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(40));
    const int other = board.addNet("X"), a = board.addNet("A");
    const auto track = [&](double x0, double y0, double x1, double y1) { return Track{other, 0, {fromMm(x0), fromMm(y0)}, {fromMm(x1), fromMm(y1)}, fromMm(0.4)}; };
    board.tracks = {track(10, 20, 20, 20), track(20, 20, 28, 28), track(28, 28, 40, 28), track(40, 28, 40, 10)};
    const double keep = toMm(board.rules.trackWidth) / 2 + 0.2 + toMm(board.rules.clearance);
    const auto beside = [&](const route::FollowWay& way, double least) {
        REQUIRE(way.found);
        REQUIRE(way.clear);
        REQUIRE(way.bows.size() + 1 == way.points.size());
        const std::vector<Point> line = way.line();
        for (Point p : line) {
            for (const Track& t : board.tracks) CHECK(trackDistance(toVec(p), t) >= least * 1e6);
        }
    };
    // Above it, from the left to over the last bend but one; below it to the other side.
    route::FollowWay way = route::followWay(board, a, 0, {fromMm(8), fromMm(23)}, {fromMm(36), fromMm(29)}, 0, {0, 0}, fromMm(2));
    beside(way, keep);
    CHECK(std::abs(toMm(way.points.back().y) - 28 - keep) < 0.01);
    CHECK(way.points.size() >= 4);
    way = route::followWay(board, a, 0, {fromMm(8), fromMm(17)}, {fromMm(39), fromMm(15)}, 0, {0, 0}, fromMm(2));
    beside(way, keep);
    CHECK(std::abs(toMm(way.points.back().x) - 40 + keep) < 0.01);
    CHECK_FALSE(route::followWay(board, a, 0, {fromMm(8), fromMm(17)}, {fromMm(55), fromMm(5)}, 0, {0, 0}, fromMm(2)).found);
    // An arc is followed by an arc.
    route::roundCorners(board, {0, 1, 2, 3}, fromMm(3));
    REQUIRE(std::any_of(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.bow != 0; }));
    way = route::followWay(board, a, 0, {fromMm(8), fromMm(17)}, {fromMm(39), fromMm(15)}, 0, {0, 0}, fromMm(2));
    beside(way, keep - 0.003);
    CHECK(std::count_if(way.bows.begin(), way.bows.end(), [](Coord bow) { return bow != 0; }) == 3);
    // Several at once beside it.
    std::vector<int> nets;
    for (int i = 0; i < 4; ++i) nets.push_back(board.addNet("D" + std::to_string(i)));
    board.footprints.push_back(padRow("U1", nets, {fromMm(5), fromMm(10)}, {0, fromMm(1)}, fromMm(1.4), fromMm(0.4)));
    std::vector<route::BundleLane> lanes;
    for (std::size_t i = 0; i < nets.size(); ++i) lanes.push_back({nets[i], {padPosition(board.footprints[0], board.footprints[0].pads[i]), 700'000}, {}});
    route::BundleOptions hugging;
    hugging.hug = 2e6;
    const route::BundleWay all = route::bundleWay(board, 0, lanes, {fromMm(38.5), fromMm(15)}, hugging);
    REQUIRE(all.clear);
    Board laid = board;
    double nearest = 1e300;
    for (std::size_t i = 0; i < nets.size(); ++i) {
        for (std::size_t k = 1; k < all.ways[i].size(); ++k) laid.tracks.push_back({nets[i], 0, all.ways[i][k - 1], all.ways[i][k], board.rules.trackWidth});
        for (const Track& t : board.tracks) nearest = std::min(nearest, trackDistance(toVec(all.ways[i].back()), t) / 1e6);
    }
    for (const drc::Violation& v : drc::check(laid).violations) {
        INFO(v.message);
        CHECK(v.type != "clearance");
        CHECK(v.type != "short");
    }
    CHECK(nearest < keep + 0.05);   // beside it, not somewhere
    // Along the edge, round the corner of the board.
    Board bare;
    bare.setRectangularOutline(fromMm(60), fromMm(40));
    const int n = bare.addNet("A");
    way = route::followWay(bare, n, 0, {fromMm(3), fromMm(10)}, {fromMm(30), fromMm(39)}, 0, {0, 0}, fromMm(2));
    REQUIRE(way.clear);
    const double in = toMm(bare.rules.edgeClearance) + toMm(bare.rules.trackWidth) / 2;
    CHECK(std::abs(40 - toMm(way.points.back().y) - in) < 0.01);
    CHECK(way.points.size() >= 3);
}

TEST_CASE("A line drawn freely becomes a track along the eight directions close to it", "[scribble]") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(40));
    const int a = board.addNet("A"), b = board.addNet("B");
    const Point from{fromMm(5), fromMm(5)}, to{fromMm(50), fromMm(30)};
    // A wave of the hand: to the right, up in a bow, on to the right.
    std::vector<Point> drawn;
    for (int i = 0; i <= 200; ++i) {
        const double t = i / 200.0;
        drawn.push_back({fromMm(5 + 45 * t), fromMm(5 + 25 / (1 + std::exp(-14 * (t - 0.5))) + 0.15 * std::sin(40 * t))});
    }
    const auto check = [&](const route::HandWay& way) {
        REQUIRE(way.clear);
        CHECK(way.points.front() == from);
        CHECK(way.points.back() == to);
        CHECK(way.points.size() <= 22);
        for (std::size_t i = 1; i < way.points.size(); ++i) {
            CHECK(route::alongEight(way.points[i - 1], way.points[i]));
            CHECK(route::trackIsClear(board, a, 0, way.points[i - 1], way.points[i]));
        }
    };
    route::HandWay way = route::scribbleWay(board, a, 0, from, drawn, to, 700'000);
    check(way);
    // It goes where the hand went, not the shortest way: low on the left, high on the right.
    const auto heightAt = [&](double x) {
        for (std::size_t i = 1; i < way.points.size(); ++i) {
            const double x0 = toMm(way.points[i - 1].x), x1 = toMm(way.points[i].x);
            if (x0 <= x && x <= x1 && x1 > x0) return toMm(way.points[i - 1].y) + (toMm(way.points[i].y) - toMm(way.points[i - 1].y)) * (x - x0) / (x1 - x0);
        }
        return -1.0;
    };
    CHECK(heightAt(15) < 8);
    CHECK(heightAt(40) > 27);
    // Something on the line: around it and back to the line.
    board.footprints.push_back(padRow("X1", {b}, {fromMm(15), fromMm(5.4)}, {0, 0}, fromMm(2), fromMm(2)));
    way = route::scribbleWay(board, a, 0, from, drawn, to, 700'000);
    check(way);
}

TEST_CASE("The old way goes when a net is drawn anew", "[loop]") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    const int a = board.addNet("A");
    board.footprints.push_back(padRow("R1", {a}, {fromMm(5), fromMm(10)}, {0, 0}, fromMm(1), fromMm(1)));
    board.footprints.push_back(padRow("R2", {a}, {fromMm(30), fromMm(10)}, {0, 0}, fromMm(1), fromMm(1)));
    const auto track = [&](double x0, double y0, double x1, double y1, int layer = 0) { return Track{a, layer, {fromMm(x0), fromMm(y0)}, {fromMm(x1), fromMm(y1)}, fromMm(0.2)}; };
    // Pad to pad, by the back in the middle.
    board.tracks = {track(5, 10, 12, 10), track(12, 10, 22, 10, 1), track(22, 10, 30, 10)};
    board.vias = {{a, {fromMm(12), fromMm(10)}, fromMm(0.6), fromMm(0.3)}, {a, {fromMm(22), fromMm(10)}, fromMm(0.6), fromMm(0.3)}};
    const Board old = board;
    std::vector<Track> laid = {track(5, 10, 10, 15), track(10, 15, 25, 15), track(25, 15, 30, 10)};
    board.tracks.insert(board.tracks.end(), laid.begin(), laid.end());
    CHECK(route::removeOldWay(board, a, laid, {fromMm(5), fromMm(10)}, 0, {fromMm(30), fromMm(10)}, 0) == 5);
    CHECK(board.tracks.size() == 3);
    CHECK(board.vias.empty());
    CHECK(findAirwires(board).empty());
    // Only a part drawn anew, from the middle of one track to the middle of another: the rest stays.
    board = old;
    laid = {track(8, 10, 8, 15), track(8, 15, 26, 15), track(26, 15, 26, 10)};
    board.tracks.insert(board.tracks.end(), laid.begin(), laid.end());
    CHECK(route::removeOldWay(board, a, laid, {fromMm(8), fromMm(10)}, 0, {fromMm(26), fromMm(10)}, 0) > 0);
    CHECK(board.tracks.size() == 5);
    CHECK(board.vias.empty());
    CHECK(findAirwires(board).empty());
    // A branch hangs on the old way: it stays whole.
    board = old;
    board.footprints.push_back(padRow("R3", {a}, {fromMm(9), fromMm(5)}, {0, 0}, fromMm(1), fromMm(1)));
    board.tracks.push_back(track(9, 5, 9, 10));
    laid = {track(5, 10, 10, 15), track(10, 15, 25, 15), track(25, 15, 30, 10)};
    board.tracks.insert(board.tracks.end(), laid.begin(), laid.end());
    CHECK(route::removeOldWay(board, a, laid, {fromMm(5), fromMm(10)}, 0, {fromMm(30), fromMm(10)}, 0) == 0);
    CHECK(findAirwires(board).empty());
}

TEST_CASE("Differential pairs are known by their names and a track is folded to match lengths") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(30));
    const int dp = board.addNet("USB_DP"), dm = board.addNet("USB_DM"), clkP = board.addNet("CLK_P"), clkN = board.addNet("CLK_N");
    board.addNet("STOP");   // ends in P, but there is no STON: no pair
    board.addNet("RX+");
    board.addNet("RX-");
    const std::vector<DiffPair> pairs = findDiffPairs(board);
    REQUIRE(pairs.size() == 3);
    CHECK(pairs[0].name == "USB");
    CHECK(pairs[0].positive == dp);
    CHECK(pairs[0].negative == dm);
    CHECK(pairs[1].name == "CLK");
    CHECK(pairs[1].positive == clkP);
    CHECK(pairs[1].negative == clkN);
    CHECK(pairs[2].name == "RX");

    // One half 40 mm, the other 36 mm: more apart than the rule allows.
    board.tracks.push_back({dp, 0, {fromMm(10), fromMm(10)}, {fromMm(50), fromMm(10)}, fromMm(0.2)});
    board.tracks.push_back({dm, 0, {fromMm(10), fromMm(10.6)}, {fromMm(46), fromMm(10.6)}, fromMm(0.2)});
    CHECK(netLength(board, dp) == 40e6);
    CHECK(netLength(board, dm) == 36e6);
    const auto skewed = [](const Board& b) {
        int count = 0;
        for (const drc::Violation& violation : drc::check(b).violations) count += violation.type == "diff_pair_skew";
        return count;
    };
    CHECK(skewed(board) == 1);

    // The shorter half is folded away from the longer one until both are 40 mm.
    const Board folded = board;  // as it is before the folding, for the second way of folding below
    const route::TuneResult result = route::tuneLength(board, 1, fromMm(40), fromMm(1.0), 0, route::Corners::Square);
    REQUIRE(result.done);
    CHECK(result.bumps == 2);
    CHECK(std::abs(netLength(board, dm) - 40e6) < 10);
    CHECK(skewed(board) == 0);
    // The bumps stand on the side that has room: away from the other track, within the rules.
    for (const Track& track : board.tracks) {
        if (track.net == dm) {
            CHECK(track.a.y >= fromMm(10.6));
            CHECK(track.b.y >= fromMm(10.6));
        }
    }
    for (const drc::Violation& violation : drc::check(board).violations) {
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
    }
    // The same with corners cut at 45 degrees: the length is met as exactly, every piece lies at 45 or 90 degrees.
    {
        Board cut = folded;
        const route::TuneResult slanted = route::tuneLength(cut, 1, fromMm(40), fromMm(1.0), 0, route::Corners::Cut);
        REQUIRE(slanted.done);
        CHECK(std::abs(netLength(cut, dm) - 40e6) < 20);
        int slants = 0;
        for (const Track& track : cut.tracks) {
            if (track.net != dm) continue;
            const Coord dx = std::abs(track.b.x - track.a.x), dy = std::abs(track.b.y - track.a.y);
            CHECK((dx == 0 || dy == 0 || std::abs(dx - dy) <= 2));
            slants += dx != 0 && dy != 0;
        }
        CHECK(slants == 4 * slanted.bumps);
        for (const drc::Violation& violation : drc::check(cut).violations) {
            CHECK(violation.type != "clearance");
            CHECK(violation.type != "short");
        }
    }
    // Round, as when nothing is said: the length is met as exactly, each corner is one arc, the bumps turn round in half
    // a circle, and the meander keeps the rules.
    {
        Board round = folded;
        const route::TuneResult rounded = route::tuneLength(round, 1, fromMm(40), fromMm(1.0));
        REQUIRE(rounded.done);
        CHECK(std::abs(netLength(round, dm) - 40e6) < 60);
        CHECK(smoothMeander(round, dm) == 4 * rounded.bumps);
        for (const drc::Violation& violation : drc::check(round).violations) {
            CHECK(violation.type != "clearance");
            CHECK(violation.type != "short");
        }
    }
    // Only a little longer: a gentle wave, of three arcs, no lower radius.
    {
        Board wave = folded;
        const double before = netLength(wave, dm);
        const route::TuneResult gentle = route::tuneLength(wave, 1, static_cast<Coord>(std::llround(before + 0.1e6)), fromMm(1.0));
        REQUIRE(gentle.done);
        CHECK(std::abs(netLength(wave, dm) - before - 0.1e6) < 60);
        CHECK(smoothMeander(wave, dm) == 3);
    }
    // Asked for more than the track can hold, it says so and leaves the board alone.
    const std::size_t before = board.tracks.size();
    const route::TuneResult tooMuch = route::tuneLength(board, 0, fromMm(400), fromMm(1.0));
    CHECK_FALSE(tooMuch.done);
    CHECK(!tooMuch.reason.empty());
    CHECK(board.tracks.size() == before);
}

namespace {
// What the check says about the copper the router laid, not about how the board was drawn.
int copperFaults(const Board& board) {
    int faults = 0;
    for (const drc::Violation& violation : drc::check(board).violations) {
        const bool counts = violation.type == "clearance" || violation.type == "short" || violation.type == "edge_clearance" || violation.type == "hole_clearance" ||
                            violation.type == "keepout" || violation.type == "track_width" || violation.type == "hole_to_hole" || violation.type == "via_size";
        if (!counts) continue;
        UNSCOPED_INFO(violation.type + ": " + violation.message);
        ++faults;
    }
    return faults;
}

Footprint padAt(const std::string& reference, double x, double y, double w, double h, int net) {
    Footprint part;
    part.reference = reference;
    part.position = {fromMm(x), fromMm(y)};
    Pad pad;
    pad.name = "1";
    pad.width = fromMm(w);
    pad.height = fromMm(h);
    pad.net = net;
    part.pads.push_back(pad);
    return part;
}
}  // namespace

TEST_CASE("The short track from a pad to the grid keeps out of a narrow keepout, cutout and hole beside it") {
    // A coarse grid: the first free cell of a small pad may lie on the other side of a sliver narrower than a cell.
    for (const int kind : {0, 1, 2}) {
        for (int step = 0; step < 20; ++step) {
            Board board;
            board.setRectangularOutline(fromMm(20), fromMm(10));
            board.rules.edgeClearance = fromMm(kind == 2 ? 0.05 : 0.01);
            board.rules.holeClearance = fromMm(0.3);
            board.rules.clearance = fromMm(0.1);
            const int net = board.addNet("A");
            const double x = 5 + step * 0.05;
            board.footprints.push_back(padAt("P1", x, 5, 0.3, 0.3, net));
            board.footprints.push_back(padAt("P2", 15, 5, 0.3, 0.3, net));
            const double from = x + 0.2 + step * 0.005;
            const std::vector<Point> sliver = {{fromMm(from), fromMm(3)}, {fromMm(from + 0.02), fromMm(3)}, {fromMm(from + 0.02), fromMm(7)}, {fromMm(from), fromMm(7)}};
            if (kind == 0) {
                Keepout keepout;
                keepout.outline = sliver;
                board.keepouts.push_back(keepout);
            } else if (kind == 1) {
                board.cutouts.push_back(sliver);
            } else {
                Footprint hole;
                hole.reference = "H1";
                hole.position = {fromMm(x + 0.75), fromMm(5)};
                Pad drilled;
                drilled.type = PadType::Mechanical;
                drilled.width = drilled.height = drilled.drill = fromMm(0.4);
                hole.pads.push_back(drilled);
                board.footprints.push_back(hole);
            }
            route::Options options;
            options.grid = fromMm(0.5);
            route::autoroute(board, options);
            INFO("kind " << kind << " step " << step);
            CHECK(copperFaults(board) == 0);
        }
    }
}

TEST_CASE("Whatever the board, what the router lays keeps every rule") {
    std::mt19937 random(20261223);
    const auto between = [&](double low, double high) { return low + (high - low) * static_cast<double>(random() % 10000) / 10000; };
    int routed = 0;
    for (int round = 0; round < 40; ++round) {
        Board board;
        const double width = between(20, 45), height = between(15, 35);
        board.setRectangularOutline(fromMm(width), fromMm(height));
        board.copperLayers = std::array{1, 2, 4, 6}[random() % 4];
        board.rules.clearance = fromMm(between(0.1, 0.25));
        board.rules.edgeClearance = fromMm(between(0.05, 0.6));
        board.rules.holeClearance = fromMm(between(0.05, 0.6));
        board.rules.trackWidth = fromMm(between(0.12, 0.3));
        if (board.copperLayers >= 4 && round % 2 == 0) board.rules.viaSpans = {{0, 1}, {1, 2}};
        std::vector<Vec2> taken;   // places of parts, holes and areas, apart from each other
        const auto place = [&](double apart) {
            for (int tries = 0; tries < 200; ++tries) {
                const Vec2 at{between(2, width - 2), between(2, height - 2)};
                if (std::all_of(taken.begin(), taken.end(), [&](Vec2 other) { return std::hypot(at.x - other.x, at.y - other.y) > apart; })) {
                    taken.push_back(at);
                    return at;
                }
            }
            return Vec2{-1, -1};
        };
        const int nets = 4 + static_cast<int>(random() % 10);
        for (int n = 1; n <= nets; ++n) {
            board.addNet("N" + std::to_string(n));
            for (int k = 0; k < 2 + static_cast<int>(random() % 2); ++k) {
                const Vec2 at = place(2.6);
                if (at.x < 0) continue;
                Footprint part = padAt("P" + std::to_string(n) + "_" + std::to_string(k), at.x, at.y, between(0.3, 1.5), between(0.3, 1.5), n);
                part.rotation = std::array{0.0, 45.0, 90.0, 17.0}[random() % 4];
                if (random() % 3 == 0) {
                    part.pads[0].drill = std::min(part.pads[0].width, part.pads[0].height) / 2;
                    part.pads[0].type = PadType::ThroughHole;
                } else if (board.copperLayers > 1 && random() % 3 == 0) {
                    part.side = Side::Back;
                }
                board.footprints.push_back(part);
            }
        }
        for (int k = 0; k < 4; ++k) {
            const Vec2 at = place(2.2);
            if (at.x < 0) continue;
            const double a = between(0.05, 0.8), b = between(0.05, 0.8);
            const std::vector<Point> area = {{fromMm(at.x - a), fromMm(at.y - b)}, {fromMm(at.x + a), fromMm(at.y - b / 2)}, {fromMm(at.x + a / 2), fromMm(at.y + b)}};
            if (k == 0) board.cutouts.push_back(area);
            if (k == 1 || k == 2) {
                Keepout keepout;
                keepout.outline = area;
                if (k == 2) keepout.layer = 0;
                board.keepouts.push_back(keepout);
            }
            if (k == 3) {
                Footprint hole;
                hole.reference = "H";
                hole.position = {fromMm(at.x), fromMm(at.y)};
                Pad drilled;
                drilled.type = PadType::Mechanical;
                drilled.width = drilled.height = drilled.drill = fromMm(between(0.4, 1.5));
                hole.pads.push_back(drilled);
                board.footprints.push_back(hole);
            }
        }
        const int before = copperFaults(board);
        route::Options options;
        options.grid = fromMm(std::array{0.1, 0.25, 0.4}[random() % 3]);
        routed += route::autoroute(board, options).routed;
        INFO("round " << round);
        CHECK(copperFaults(board) <= before);
    }
    CHECK(routed > 200);
}

TEST_CASE("A track leaves a pad narrowed when its neighbours leave no room for its width") {
    // Three tall pads in a row 0.5 mm apart, 0.25 wide: 0.25 between them. A track 0.6 wide with 0.1 of
    // clearance has no room to leave the middle one along the pads, past its two neighbours; one 0.1 wide has.
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(20));
    board.rules.clearance = fromMm(0.1);
    board.rules.trackWidth = fromMm(0.6);
    board.rules.minTrackWidth = fromMm(0.1);
    const int left = board.addNet("L"), mid = board.addNet("M"), right = board.addNet("R");
    Footprint chip;
    chip.reference = "U1";
    chip.position = {fromMm(10), fromMm(5)};
    const int nets[3] = {left, mid, right};
    for (int i = 0; i < 3; ++i) {
        Pad pad;
        pad.name = std::to_string(i + 1);
        pad.offset = {fromMm(0.5 * (i - 1)), 0};
        pad.width = fromMm(0.25);
        pad.height = fromMm(1.6);
        pad.net = nets[i];
        chip.pads.push_back(pad);
    }
    board.footprints.push_back(chip);
    const Point pad{fromMm(10), fromMm(5)}, far{fromMm(10), fromMm(9)};
    // At its full width it has no room between the two neighbours; at 0.1 it has.
    REQUIRE_FALSE(route::trackIsClear(board, mid, 0, pad, far));
    REQUIRE(route::trackIsClear(board, mid, 0, pad, far, fromMm(0.1)));
    const route::Neck neck = route::neckDown(board, mid, 0, pad, far, true, false);
    REQUIRE(neck.found);
    REQUIRE(neck.atStart);
    REQUIRE(neck.width == fromMm(0.1));
    REQUIRE(neck.split.x == pad.x);
    // It widens as soon as it is past the pads (their ends are 0.8 above the middle), and no later than 0.2 after.
    REQUIRE(neck.split.y > fromMm(5.8));
    REQUIRE(neck.split.y <= fromMm(6.3));
    REQUIRE(route::trackIsClear(board, mid, 0, neck.split, far));
    REQUIRE(route::trackIsClear(board, mid, 0, pad, neck.split, neck.width));
    // Coming the other way it narrows at its end.
    const route::Neck arriving = route::neckDown(board, mid, 0, far, pad, false, true);
    REQUIRE(arriving.found);
    REQUIRE_FALSE(arriving.atStart);
    REQUIRE(arriving.split == neck.split);
    // Not without a pad at an end, not when the rules have no narrower width, not when there is room anyway,
    // and not when the narrow piece would have to be longer than allowed.
    REQUIRE_FALSE(route::neckDown(board, mid, 0, pad, far, false, false).found);
    REQUIRE_FALSE(route::neckDown(board, mid, 0, pad, far, true, false, fromMm(0.5)).found);
    // A width and a length of their own in the rules, the width never under the narrowest track.
    REQUIRE(route::neckDown(board, mid, 0, pad, far, true, false).width == board.rules.minTrackWidth);
    const Coord narrowest = board.rules.minTrackWidth;
    board.rules.neckWidth = narrowest + fromMm(0.02);
    REQUIRE(route::neckDown(board, mid, 0, pad, far, true, false).width == narrowest + fromMm(0.02));
    board.rules.neckWidth = narrowest / 2;
    REQUIRE(route::neckDown(board, mid, 0, pad, far, true, false).width == narrowest);
    board.rules.neckLength = fromMm(0.2);
    REQUIRE_FALSE(route::neckDown(board, mid, 0, pad, far, true, false).found);
    REQUIRE(io::readBoard(io::writeBoard(board)).rules == board.rules);
    board.rules.neckWidth = board.rules.neckLength = 0;
    board.rules.minTrackWidth = fromMm(0.6);
    REQUIRE_FALSE(route::neckDown(board, mid, 0, pad, far, true, false).found);
    board.rules.minTrackWidth = fromMm(0.1);
    board.rules.trackWidth = fromMm(0.1);
    REQUIRE_FALSE(route::neckDown(board, mid, 0, pad, far, true, false).found);
}

TEST_CASE("The autorouter keeps to the track width and the vias of an area with its own rules") {
    // Two rows of pads leave a gap only a narrow track fits through; an area there asks for one.
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    board.rules.trackWidth = fromMm(0.6);
    board.rules.clearance = fromMm(0.2);
    board.rules.minTrackWidth = fromMm(0.1);
    const int net = board.addNet("SIG"), below = board.addNet("BELOW"), above = board.addNet("ABOVE");
    const auto part = [&](const std::string& name, int of, double x, double y, double w, double h) {
        Footprint footprint;
        footprint.reference = name;
        footprint.position = {fromMm(x), fromMm(y)};
        Pad pad;
        pad.name = "1";
        pad.net = of;
        pad.width = fromMm(w);
        pad.height = fromMm(h);
        pad.type = PadType::ThroughHole;   // on both layers: there is no other way round
        pad.drill = fromMm(0.8);
        footprint.pads = {pad};
        board.footprints.push_back(footprint);
    };
    part("J1", net, 5, 10, 1.5, 1.5);
    part("J2", net, 35, 10, 1.5, 1.5);
    part("W1", below, 20, 5, 2, 8.8);      // up to y = 9.4 and, with the next, a gap of 0.8 mm
    part("W2", above, 20, 14.8, 2, 9.2);   // from y = 10.2
    Board closed = board;
    CHECK(route::autoroute(closed).routed == 0);
    board.ruleAreas.push_back({"tight", -1, {{fromMm(17), fromMm(7)}, {fromMm(23), fromMm(7)}, {fromMm(23), fromMm(13)}, {fromMm(17), fromMm(13)}}, 0, 0, fromMm(0.25)});
    Board routed = board;
    CHECK(route::autoroute(routed).routed == 1);
    for (const Track& track : routed.tracks) {
        const bool inside = track.a.x >= fromMm(17) && track.a.x <= fromMm(23) && track.b.x >= fromMm(17) && track.b.x <= fromMm(23);
        INFO(toMm(track.a.x) << "," << toMm(track.a.y) << " - " << toMm(track.b.x) << "," << toMm(track.b.y));
        CHECK(track.width == (inside ? fromMm(0.25) : fromMm(0.6)));
    }
    for (const drc::Violation& violation : drc::check(routed).violations) {
        INFO(violation.message);
        CHECK(violation.severity != Severity::Error);
    }
    // Vias: a net whose ends are on two faces goes through one inside the area, of its size.
    Board faces;
    faces.setRectangularOutline(fromMm(30), fromMm(20));
    const int down = faces.addNet("DOWN");
    for (const auto& [name, x, side] : {std::tuple{"A", 5.0, Side::Front}, std::tuple{"B", 25.0, Side::Back}}) {
        Footprint footprint;
        footprint.reference = name;
        footprint.position = {fromMm(x), fromMm(10)};
        footprint.side = side;
        Pad pad;
        pad.name = "1";
        pad.net = down;
        pad.width = pad.height = fromMm(1);
        footprint.pads = {pad};
        faces.footprints.push_back(footprint);
    }
    RuleArea small;
    small.outline = {{fromMm(0), fromMm(0)}, {fromMm(30), fromMm(0)}, {fromMm(30), fromMm(20)}, {fromMm(0), fromMm(20)}};
    small.viaDiameter = fromMm(0.45);
    small.viaDrill = fromMm(0.2);
    faces.ruleAreas.push_back(small);
    CHECK(route::autoroute(faces).routed == 1);
    REQUIRE(faces.vias.size() == 1);
    CHECK(faces.vias[0].diameter == fromMm(0.45));
    CHECK(faces.vias[0].drill == fromMm(0.2));
    const Board loaded = io::readBoard(io::writeBoard(faces));
    CHECK(loaded.ruleAreas == faces.ruleAreas);
}

TEST_CASE("Clearances between two sides stand in place of those of the classes, for the check, the pours and the routers") {
    std::vector<PairClearance> rules;
    std::string problem;
    int line = 0;
    REQUIRE(parsePairClearances("# mains\nHV_* : * = 2,5 mm\n@FAST : CS# = 0.125  # tight\n\n", rules, &problem, &line));
    REQUIRE(rules.size() == 2);
    CHECK(rules[0] == PairClearance{"HV_*", "*", fromMm(2.5)});
    CHECK(rules[1] == PairClearance{"@FAST", "CS#", fromMm(0.125)});
    CHECK(pairClearanceText(rules) == "HV_* : * = 2.5\n@FAST : CS# = 0.125\n");
    std::vector<PairClearance> again;
    REQUIRE(parsePairClearances(pairClearanceText(rules), again));
    CHECK(again == rules);
    for (const char* bad : {"A : B", "A = 2", " : B = 2", "A : B = 0", "A : B = -1", "A : B = x", "A : B = 1.2.3"}) {
        CHECK_FALSE(parsePairClearances(std::string("OK : OK = 1\n") + bad, again, &problem, &line));
        CHECK(line == 2);
        CHECK(again == rules);   // left as it was
    }
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    const int hv = board.addNet("HV_L"), hv2 = board.addNet("HV_N"), sig = board.addNet("SIG"), cs = board.addNet("CS#");
    NetClass fast;
    fast.name = "FAST";
    fast.patterns = {"SIG"};
    fast.clearance = fromMm(0.3);
    board.rules.classes.push_back(fast);
    board.rules.pairClearances = {{"HV_*", "HV_*", fromMm(1)}, rules[0], rules[1]};
    CHECK(board.clearanceBetween(hv, hv2) == fromMm(1));
    CHECK(board.clearanceBetween(sig, hv) == fromMm(2.5));
    CHECK(board.clearanceBetween(hv, sig) == fromMm(2.5));
    CHECK(board.clearanceBetween(sig, cs) == fromMm(0.125));   // tighter than its class
    CHECK(board.widestClearance() == fromMm(2.5));
    // The check, 1 mm apart: too near for the mains, fine between the others.
    board.tracks.push_back({hv, 0, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)}, fromMm(0.2)});
    board.tracks.push_back({sig, 0, {fromMm(5), fromMm(11.2)}, {fromMm(35), fromMm(11.2)}, fromMm(0.2)});
    board.tracks.push_back({cs, 0, {fromMm(5), fromMm(11.6)}, {fromMm(35), fromMm(11.6)}, fromMm(0.2)});
    int near = 0;
    for (const drc::Violation& violation : drc::check(board).violations) near += violation.type == "clearance";
    CHECK(near == 2);
    CHECK_FALSE(route::trackIsClear(board, sig, 0, {fromMm(5), fromMm(8)}, {fromMm(35), fromMm(8)}, fromMm(0.2)));
    CHECK(route::trackIsClear(board, sig, 0, {fromMm(5), fromMm(7.2)}, {fromMm(35), fromMm(7.2)}, fromMm(0.2)));
    // A net routed by itself goes round at that distance.
    Board routed = board;
    routed.tracks.resize(1);
    routed.tracks[0] = {hv, 0, {fromMm(20), fromMm(5)}, {fromMm(20), fromMm(15)}, fromMm(0.4), true};
    routed.rules.layerUse = {};
    for (const auto& [name, x] : {std::pair{"A", 5.0}, std::pair{"B", 35.0}}) {
        Footprint footprint;
        footprint.reference = name;
        footprint.position = {fromMm(x), fromMm(10)};
        Pad pad;
        pad.name = "1";
        pad.net = sig;
        pad.width = pad.height = fromMm(1);
        footprint.pads = {pad};
        routed.footprints.push_back(footprint);
    }
    CHECK(route::autoroute(routed).routed == 1);
    for (const drc::Violation& violation : drc::check(routed).violations) CHECK(violation.type != "clearance");
    CHECK(io::readBoard(io::writeBoard(board)).rules == board.rules);
}

TEST_CASE("Routers use the tighter clearance of an area for copper wholly inside it") {
    // Two pads 0.6 mm apart edge to edge; a track 0.2 wide between them needs 0.2 + 2 x clearance.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.rules.clearance = fromMm(0.3);
    board.rules.trackWidth = fromMm(0.2);
    board.footprints = {test::testPoint("A", 10, 9.4, 0.6), test::testPoint("B", 10, 10.6, 0.6), test::testPoint("S", 5, 10, 0.6), test::testPoint("T", 15, 10, 0.6)};
    test::connect(board, "NA", "A", "1");
    test::connect(board, "NB", "B", "1");
    test::connect(board, "SIG", "S", "1");
    test::connect(board, "SIG", "T", "1");
    const int sig = board.findNet("SIG"), na = board.findNet("NA");
    const Shape pad = padShape(board.footprints[0], board.footprints[0].pads[0]);
    REQUIRE(board.clearanceAround(sig, na, pad, 0) == fromMm(0.3));
    const Point from{fromMm(5), fromMm(10)}, to{fromMm(15), fromMm(10)};
    REQUIRE_FALSE(route::trackIsClear(board, sig, 0, from, to));
    // An area with 0.1 around the two pads and their surroundings: the gap is wide enough now.
    board.ruleAreas.push_back({"tight", -1, {{fromMm(8), fromMm(8)}, {fromMm(12), fromMm(8)}, {fromMm(12), fromMm(12)}, {fromMm(8), fromMm(12)}}, fromMm(0.1), 0});
    REQUIRE(board.clearanceAround(sig, na, pad, 0) == fromMm(0.1));
    REQUIRE(board.clearanceAround(sig, na, pad, 1) == fromMm(0.1));
    REQUIRE(route::trackIsClear(board, sig, 0, from, to));
    // On another layer only, the area says nothing here.
    board.ruleAreas[0].layer = 1;
    REQUIRE(board.clearanceAround(sig, na, pad, 0) == fromMm(0.3));
    board.ruleAreas[0].layer = -1;
    // Too small to hold the room of the usual clearance around the pad: not used.
    Board small = board;
    small.ruleAreas[0].outline = {{fromMm(9.6), fromMm(9)}, {fromMm(10.4), fromMm(9)}, {fromMm(10.4), fromMm(11)}, {fromMm(9.6), fromMm(11)}};
    REQUIRE(small.clearanceAround(sig, na, pad, 0) == fromMm(0.3));
    // A wider area over the middle of the pad goes before a tighter one.
    Board both = board;
    both.ruleAreas.push_back({"mains", -1, {{fromMm(9), fromMm(9)}, {fromMm(11), fromMm(9)}, {fromMm(11), fromMm(9.8)}, {fromMm(9), fromMm(9.8)}}, fromMm(1.0), 0});
    REQUIRE(both.clearanceAround(sig, na, pad, 0) == fromMm(1.0));

    // The autorouter takes the straight way between the two pads, and the rule check has nothing against it.
    const route::Result result = route::autoroute(board);
    REQUIRE(result.failed == 0);
    double length = 0;
    for (const Track& track : board.tracks) {
        if (track.net == sig) length += std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y));
    }
    REQUIRE(length < 10.5e6);   // 10 mm straight; around the pads it would be far more
    for (const drc::Violation& violation : drc::check(board).violations) {
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
    }
    // Without the area it has to go around.
    Board plain = board;
    plain.tracks.clear();
    plain.vias.clear();
    plain.ruleAreas.clear();
    route::autoroute(plain);
    double around = 0;
    for (const Track& track : plain.tracks) {
        if (track.net == sig) around += std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y));
    }
    REQUIRE(around > 10.5e6);
}

TEST_CASE("The autorouter lays the tracks of an impedance class as wide as each layer asks") {
    // Four layers with a thin prepreg under the front and a thick one over the back: 50 ohm is another width on each.
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    std::vector<Board::StackLayer> stack = defaultStackup(4, fromMm(1.6));
    stack[1].thickness = fromMm(0.1);
    stack[5].thickness = fromMm(0.3);
    setStackup(board, stack);
    board.footprints = {test::testPoint("A", 5, 10, 0.6), test::testPoint("B", 25, 10, 0.6), test::testPoint("C", 5, 4, 0.6), test::testPoint("D", 25, 4, 0.6)};
    board.footprints[1].side = Side::Back;
    test::connect(board, "RF", "A", "1");
    test::connect(board, "RF", "B", "1");
    test::connect(board, "LED", "C", "1");
    test::connect(board, "LED", "D", "1");
    NetClass radio;
    radio.name = "Z50";
    radio.patterns = {"RF"};
    radio.impedance = 50;
    board.rules.classes.push_back(radio);
    const int rf = board.findNet("RF"), led = board.findNet("LED");
    const Coord front = board.trackWidthOn(rf, 0), back = board.trackWidthOn(rf, 3);
    REQUIRE(front != back);
    REQUIRE(front != board.rules.trackWidth);

    const route::Result result = route::autoroute(board);
    REQUIRE(result.failed == 0);
    std::set<int> layers;
    for (const Track& track : board.tracks) {
        if (track.net == rf) {
            layers.insert(track.layer);
            CHECK(track.width == board.trackWidthOn(rf, track.layer));
        } else if (track.net == led) {
            CHECK(track.width == board.rules.trackWidth);   // the others as before
        }
    }
    REQUIRE(layers.count(0) == 1);
    REQUIRE(layers.count(3) == 1);   // the pad on the back is reached on the back
    for (const drc::Violation& violation : drc::check(board).violations) {
        CHECK(violation.type != "impedance");
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
        CHECK(violation.type != "unconnected");
    }
}

namespace {

// The tracks of a net as one line along the eight directions from `from` to `to`: no loose corner, no
// two pieces in one line at a corner, nothing slanted at another angle.
void checkOneLine(const Board& board, int net, Point from, Point to) {
    std::vector<Track> pieces;
    for (const Track& t : board.tracks) {
        if (t.net == net) pieces.push_back(t);
    }
    std::map<std::pair<Coord, Coord>, std::vector<std::size_t>> at;
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        const Track& t = pieces[i];
        const Coord dx = std::abs(t.b.x - t.a.x), dy = std::abs(t.b.y - t.a.y);
        CHECK((dx == 0 || dy == 0 || std::abs(dx - dy) < 10));
        at[{t.a.x, t.a.y}].push_back(i);
        at[{t.b.x, t.b.y}].push_back(i);
    }
    for (const auto& [where, list] : at) {
        const bool end = where == std::pair{from.x, from.y} || where == std::pair{to.x, to.y};
        CHECK(list.size() == (end ? 1u : 2u));
        if (list.size() != 2) continue;
        const Point p{where.first, where.second};
        const Track& u = pieces[list[0]];
        const Track& v = pieces[list[1]];
        const Point q = u.a == p ? u.b : u.a, r = v.a == p ? v.b : v.a;
        const double cross = static_cast<double>(q.x - p.x) * static_cast<double>(r.y - p.y) - static_cast<double>(q.y - p.y) * static_cast<double>(r.x - p.x);
        CHECK(std::abs(cross) > 1e6);   // a real corner, not two pieces of one straight
    }
}

}  // namespace

TEST_CASE("Pushes one after another leave no stairs; a pair pushes as one; a corner is dragged") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    const int a = board.addNet("A"), b = board.addNet("B");
    board.tracks.push_back({b, 0, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)}, fromMm(0.25)});
    // Two pushes from above side by side with a gap between: B does not come back up in the gap for
    // nothing, it stays down under both in one line.
    const route::Shove first = route::shoveTracks(board, a, 0, {fromMm(12), fromMm(10.3)}, {fromMm(28), fromMm(10.3)});
    REQUIRE(first.ok);
    Board once = board;
    once.tracks = first.tracks;
    once.tracks.push_back({a, 0, {fromMm(12), fromMm(10.3)}, {fromMm(28), fromMm(10.3)}, once.trackWidthOf(a)});
    const route::Shove second = route::shoveTracks(once, a, 0, {fromMm(29), fromMm(10.3)}, {fromMm(33), fromMm(10.3)});
    REQUIRE(second.ok);
    Board twice = once;
    twice.tracks = second.tracks;
    twice.tracks.push_back({a, 0, {fromMm(29), fromMm(10.3)}, {fromMm(33), fromMm(10.3)}, twice.trackWidthOf(a)});
    checkOneLine(twice, b, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)});
    CHECK(std::count_if(twice.tracks.begin(), twice.tracks.end(), [&](const Track& t) { return t.net == b; }) <= 5);   // down once, up once
    for (const drc::Violation& violation : drc::check(twice).violations) {
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
    }

    // A differential pair laid across B's way pushes it beyond both tracks; the pair keeps its tracks.
    Board pairBoard;
    pairBoard.setRectangularOutline(fromMm(40), fromMm(30));
    const int p = pairBoard.addNet("D_P"), n = pairBoard.addNet("D_N"), o = pairBoard.addNet("O");
    pairBoard.tracks.push_back({o, 0, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)}, fromMm(0.25)});
    const std::vector<Track> pair = {{p, 0, {fromMm(12), fromMm(10.2)}, {fromMm(28), fromMm(10.2)}, fromMm(0.2)},
                                     {n, 0, {fromMm(12), fromMm(10.6)}, {fromMm(28), fromMm(10.6)}, fromMm(0.2)}};
    const route::Shove both = route::shoveMany(pairBoard, pair);
    REQUIRE(both.ok);
    CHECK(both.moved >= 1);
    Board laid = pairBoard;
    laid.tracks = both.tracks;
    CHECK(std::none_of(laid.tracks.begin(), laid.tracks.end(), [&](const Track& t) { return t.net == p || t.net == n; }));
    laid.tracks.insert(laid.tracks.end(), pair.begin(), pair.end());
    for (const drc::Violation& violation : drc::check(laid).violations) {
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
    }
    checkOneLine(laid, o, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)});
    // A track of the pair already laid in the way of the other is never pushed: refused.
    Board inWay = pairBoard;
    inWay.tracks.push_back({n, 0, {fromMm(12), fromMm(20.1)}, {fromMm(28), fromMm(20.1)}, fromMm(0.2)});
    CHECK_FALSE(route::shoveMany(inWay, {{p, 0, {fromMm(12), fromMm(20)}, {fromMm(28), fromMm(20)}, fromMm(0.2)}}).ok);

    // A corner dragged: A runs (5,5)-(20,5)-(20,20); its corner goes to (24,8), B's short track there is pushed.
    Board cornerBoard;
    cornerBoard.setRectangularOutline(fromMm(40), fromMm(30));
    const int ca = cornerBoard.addNet("A"), cb = cornerBoard.addNet("B");
    cornerBoard.tracks.push_back({ca, 0, {fromMm(5), fromMm(5)}, {fromMm(20), fromMm(5)}, fromMm(0.25)});
    cornerBoard.tracks.push_back({ca, 0, {fromMm(20), fromMm(5)}, {fromMm(20), fromMm(20)}, fromMm(0.25)});
    const route::Drag dragged = route::dragCorner(cornerBoard, 0, true, {fromMm(24), fromMm(8)});
    REQUIRE(dragged.ok);
    Board moved = cornerBoard;
    moved.tracks = dragged.tracks;
    checkOneLine(moved, ca, {fromMm(5), fromMm(5)}, {fromMm(20), fromMm(20)});
    CHECK(std::any_of(moved.tracks.begin(), moved.tracks.end(), [&](const Track& t) { return t.net == ca && (t.a == Point{fromMm(24), fromMm(8)} || t.b == Point{fromMm(24), fromMm(8)}); }));
    // With a via of B beside the new corner: the via steps aside, or without shove the drag is refused.
    cornerBoard.vias.push_back({cb, {fromMm(24.4), fromMm(8.4)}, fromMm(0.6), fromMm(0.3)});
    const route::Drag into = route::dragCorner(cornerBoard, 0, true, {fromMm(24), fromMm(8)});
    REQUIRE(into.ok);
    CHECK(into.moved >= 1);
    Board pushedB = cornerBoard;
    pushedB.tracks = into.tracks;
    pushedB.vias = into.vias;
    for (const drc::Violation& violation : drc::check(pushedB).violations) {
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
    }
    CHECK_FALSE(route::dragCorner(cornerBoard, 0, true, {fromMm(24), fromMm(8)}, false).ok);
    // Not a corner of two tracks: the loose end, a via on it, a branch.
    CHECK_FALSE(route::dragCorner(cornerBoard, 0, false, {fromMm(6), fromMm(8)}).ok);
    Board viaBoard = cornerBoard;
    viaBoard.vias.push_back({ca, {fromMm(20), fromMm(5)}, fromMm(0.6), fromMm(0.3)});
    CHECK_FALSE(route::dragCorner(viaBoard, 0, true, {fromMm(24), fromMm(8)}).ok);
    Board branch = cornerBoard;
    branch.tracks.push_back({ca, 0, {fromMm(20), fromMm(5)}, {fromMm(20), fromMm(1)}, fromMm(0.25)});
    CHECK_FALSE(route::dragCorner(branch, 0, true, {fromMm(24), fromMm(8)}).ok);
}

TEST_CASE("A track drawn by hand pushes tracks of other nets aside") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    const int a = board.addNet("A"), b = board.addNet("B"), c = board.addNet("C");
    // B runs level along y = 10; C along y = 20 (far away), in two pieces with a corner.
    board.tracks.push_back({b, 0, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)}, fromMm(0.25)});
    board.tracks.push_back({c, 0, {fromMm(5), fromMm(20)}, {fromMm(20), fromMm(20)}, fromMm(0.25)});
    board.tracks.push_back({c, 0, {fromMm(20), fromMm(20)}, {fromMm(35), fromMm(20)}, fromMm(0.25)});
    // A new track of A just above B, too close for the rules: B is pushed down under it.
    const Point from = {fromMm(12), fromMm(10.3)}, to = {fromMm(28), fromMm(10.3)};
    REQUIRE_FALSE(route::trackIsClear(board, a, 0, from, to));
    const route::Shove pushed = route::shoveTracks(board, a, 0, from, to);
    REQUIRE(pushed.ok);
    CHECK(pushed.moved == 1);
    Board after = board;
    after.tracks = pushed.tracks;
    CHECK(route::trackIsClear(after, a, 0, from, to));
    after.tracks.push_back({a, 0, from, to, after.trackWidthOf(a)});
    // B still runs from its start to its end, one line of pieces along the eight directions, now under A.
    std::vector<Track> bs;
    for (const Track& t : after.tracks) {
        if (t.net == b) bs.push_back(t);
    }
    REQUIRE(bs.size() >= 3);
    for (const Track& t : bs) {
        const Coord dx = std::abs(t.b.x - t.a.x), dy = std::abs(t.b.y - t.a.y);
        CHECK((dx == 0 || dy == 0 || std::abs(dx - dy) < 10));
        CHECK(std::max(t.a.y, t.b.y) <= fromMm(10.01));   // it went down, away from A
    }
    // One line: every corner is shared by two pieces, only the two ends are not.
    std::map<std::pair<Coord, Coord>, int> ends;
    for (const Track& t : bs) ++ends[{t.a.x, t.a.y}], ++ends[{t.b.x, t.b.y}];
    int loose = 0;
    for (const auto& [where, count] : ends) loose += count % 2;
    CHECK(loose == 2);
    CHECK(ends.count({fromMm(5), fromMm(10)}) == 1);
    CHECK(ends.count({fromMm(35), fromMm(10)}) == 1);
    // C was not touched.
    CHECK(std::count_if(after.tracks.begin(), after.tracks.end(), [&](const Track& t) { return t.net == c; }) == 2);
    for (const drc::Violation& violation : drc::check(after).violations) {
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
    }
    // A pushed track pushes on: C a little under B goes down too, the slant of C with it.
    {
        Board two = board;
        two.tracks[1] = {c, 0, {fromMm(3), fromMm(9.5)}, {fromMm(18), fromMm(9.5)}, fromMm(0.25)};
        two.tracks[2] = {c, 0, {fromMm(18), fromMm(9.5)}, {fromMm(22.5), fromMm(5)}, fromMm(0.25)};
        two.tracks.push_back({c, 0, {fromMm(22.5), fromMm(5)}, {fromMm(37), fromMm(5)}, fromMm(0.25)});
        REQUIRE(route::trackIsClear(two, c, 0, two.tracks[1].a, two.tracks[1].b, fromMm(0.25)));
        const route::Shove chain = route::shoveTracks(two, a, 0, from, to);
        REQUIRE(chain.ok);
        CHECK(chain.moved >= 2);
        Board pushedTwo = two;
        pushedTwo.tracks = chain.tracks;
        pushedTwo.tracks.push_back({a, 0, from, to, pushedTwo.trackWidthOf(a)});
        for (const drc::Violation& violation : drc::check(pushedTwo).violations) {
            CHECK(violation.type != "clearance");
            CHECK(violation.type != "short");
        }
    }
    // Pushed again from the other side, a track at a corner is followed through it.
    const route::Shove corner = route::shoveTracks(board, a, 0, {fromMm(15), fromMm(19.7)}, {fromMm(25), fromMm(19.7)});
    REQUIRE(corner.ok);
    // What cannot be pushed stops it: a track that would be crossed, one that is locked, a via in the way.
    CHECK_FALSE(route::shoveTracks(board, a, 0, {fromMm(20), fromMm(5)}, {fromMm(20), fromMm(15)}).ok);
    Board locked = board;
    locked.tracks[0].locked = true;
    CHECK_FALSE(route::shoveTracks(locked, a, 0, from, to).ok);
    Board withVia = board;
    withVia.vias.push_back({b, {fromMm(20), fromMm(10.3)}, fromMm(0.6), fromMm(0.3)});
    CHECK_FALSE(route::shoveTracks(withVia, a, 0, from, to).ok);
    // A push into the edge of the board does not keep the rules: refused.
    Board edge;
    edge.setRectangularOutline(fromMm(40), fromMm(30));
    const int ea = edge.addNet("A"), eb = edge.addNet("B");
    edge.tracks.push_back({eb, 0, {fromMm(5), fromMm(0.5)}, {fromMm(35), fromMm(0.5)}, fromMm(0.25)});
    CHECK_FALSE(route::shoveTracks(edge, ea, 0, {fromMm(12), fromMm(0.8)}, {fromMm(28), fromMm(0.8)}).ok);
}

namespace {

// Two small pads of a pair, 0.8 mm apart one above the other: the end of a connector.
Footprint pairEnd(const std::string& reference, double x, double y, int plus, int minus, bool swapped = false) {
    Footprint part;
    part.reference = reference;
    part.name = "PAIR";
    part.position = {fromMm(x), fromMm(y)};
    for (int i = 0; i < 2; ++i) {
        Pad pad;
        pad.name = std::to_string(i + 1);
        pad.offset = {0, fromMm(i == 0 ? 0.4 : -0.4)};
        pad.width = pad.height = fromMm(0.35);
        pad.net = (i == 0) != swapped ? plus : minus;
        part.pads.push_back(pad);
    }
    return part;
}

}  // namespace

TEST_CASE("A differential pair is routed around what is in its way, through vias where it must, and evened out") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(30));
    const int plus = board.addNet("USB_DP"), minus = board.addNet("USB_DM"), other = board.addNet("WALL");
    board.rules.diffPairGap = fromMm(0.2);
    board.footprints.push_back(pairEnd("J1", 8, 15, plus, minus));
    board.footprints.push_back(pairEnd("J2", 52, 18, plus, minus));
    // A block in the middle on the top: the pair goes around it.
    board.tracks.push_back({other, 0, {fromMm(30), fromMm(10)}, {fromMm(30), fromMm(22)}, fromMm(1)});
    const DiffPair pair = findDiffPairs(board).at(0);
    Board around = board;
    route::PairRouteResult done = route::routeDiffPair(around, pair);
    INFO(done.reason);
    REQUIRE(done.done);
    REQUIRE(done.vias == 0);
    requireClean(around);
    // Both nets are complete; the two tracks run as a pair at the gap of the rules.
    for (const Airwire& wire : findAirwires(around)) REQUIRE((wire.net != plus && wire.net != minus));
    const DiffPairCoupling coupling = diffPairCoupling(around, pair, board.rules.diffPairGap);
    REQUIRE(coupling.coupled > 30e6);
    REQUIRE(coupling.off < 2e6);
    REQUIRE(done.skewMm <= 0.025 + 1e-6);

    // A wall across the whole top: the pair goes down to the bottom through two vias and back up.
    Board walled = board;
    walled.tracks.back() = {other, 0, {fromMm(30), fromMm(0.8)}, {fromMm(30), fromMm(29.2)}, fromMm(1)};
    done = route::routeDiffPair(walled, pair);
    INFO(done.reason);
    REQUIRE(done.done);
    REQUIRE(done.vias == 4);
    requireClean(walled);
    for (const Airwire& wire : findAirwires(walled)) REQUIRE((wire.net != plus && wire.net != minus));
    // Without vias there is no way: nothing is laid, and it says why.
    Board stuck = board;
    stuck.tracks.back() = walled.tracks[0];
    route::PairRouteOptions noVias;
    noVias.vias = false;
    done = route::routeDiffPair(stuck, pair, noVias);
    REQUIRE(!done.done);
    REQUIRE(done.reason.find("no way") != std::string::npos);
    REQUIRE(stuck.tracks.size() == board.tracks.size());

    // Pads the other way round at one end: the pair goes around that part and comes in from its other side.
    Board crossed = board;
    crossed.footprints[1] = pairEnd("J2", 52, 18, plus, minus, true);
    done = route::routeDiffPair(crossed, pair);
    INFO(done.reason);
    REQUIRE(done.done);
    requireClean(crossed);
    for (const Airwire& wire : findAirwires(crossed)) REQUIRE((wire.net != plus && wire.net != minus));
    // With no room behind either part it cannot: the tracks would have to cross.
    Board cornered = board;
    cornered.footprints[0] = pairEnd("J1", 1.2, 15, plus, minus);
    cornered.footprints[1] = pairEnd("J2", 58.8, 18, plus, minus, true);
    done = route::routeDiffPair(cornered, pair);
    REQUIRE(!done.done);
    REQUIRE(done.reason.find("cross") != std::string::npos);
    // A gap under the clearance between the nets is refused.
    Board tight = board;
    tight.rules.diffPairGap = tight.rules.clearance / 2;
    REQUIRE(!route::routeDiffPair(tight, pair).done);
}

TEST_CASE("A BGA and a 0.4 mm QFN are fanned out: dog bones and staggered vias that keep the rules") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    board.rules.clearance = fromMm(0.1);
    board.rules.minTrackWidth = fromMm(0.1);
    board.rules.viaDiameter = fromMm(0.4);
    board.rules.viaDrill = fromMm(0.2);
    // 6 x 6 balls of 0.4 mm at 0.8 mm.
    Footprint bga;
    bga.reference = "U1";
    bga.position = {fromMm(10), fromMm(10)};
    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 6; ++j) {
            Pad pad;
            pad.name = std::string(1, static_cast<char>('A' + j)) + std::to_string(i + 1);
            pad.shape = PadShape::Circle;
            pad.width = pad.height = fromMm(0.4);
            pad.offset = {fromMm((i - 2.5) * 0.8), fromMm((j - 2.5) * 0.8)};
            pad.net = board.addNet("B" + pad.name);
            bga.pads.push_back(pad);
        }
    }
    board.footprints.push_back(bga);
    // 32 pads at 0.4 mm on four sides, and the pad under the body.
    Footprint qfn;
    qfn.reference = "U2";
    qfn.position = {fromMm(28), fromMm(10)};
    qfn.rotation = 90;
    for (int side = 0; side < 4; ++side) {
        for (int k = 0; k < 8; ++k) {
            Pad pad;
            pad.name = std::to_string(side * 8 + k + 1);
            const double along = (k - 3.5) * 0.4;
            pad.width = side % 2 == 0 ? fromMm(0.7) : fromMm(0.2);
            pad.height = side % 2 == 0 ? fromMm(0.2) : fromMm(0.7);
            pad.offset = side == 0 ? Point{fromMm(2), fromMm(along)} : side == 1 ? Point{fromMm(along), fromMm(2)}
                       : side == 2 ? Point{fromMm(-2), fromMm(along)} : Point{fromMm(along), fromMm(-2)};
            pad.net = board.addNet("Q" + pad.name);
            qfn.pads.push_back(pad);
        }
    }
    Pad thermal;
    thermal.name = "33";
    thermal.width = thermal.height = fromMm(2.6);
    thermal.net = board.addNet("GND");
    qfn.pads.push_back(thermal);
    board.footprints.push_back(qfn);
    const auto clean = [](const Board& which) {
        for (const drc::Violation& violation : drc::check(which).violations) {
            if (violation.type == "unconnected" || violation.type == "paste_ratio") continue;
            INFO(violation.type << ": " << violation.message);
            REQUIRE(false);
        }
    };

    route::FanoutResult done = route::fanout(board, 0);
    REQUIRE(done.kind == "bga");
    REQUIRE(done.vias == 16);   // the inner 4 x 4; the outer ring escapes on the top
    REQUIRE(done.skipped == 0);
    // Each via sits in the middle between four balls, towards the corner of its quarter.
    for (const Via& via : board.vias) {
        const double x = toMm(via.position.x) - 10, y = toMm(via.position.y) - 10;
        REQUIRE(std::abs(std::remainder(x, 0.8)) < 1e-6);
        REQUIRE(std::abs(std::remainder(y, 0.8)) < 1e-6);
    }
    clean(board);
    // Again: every ball is joined already, nothing more is laid.
    REQUIRE(route::fanout(board, 0).vias == 0);
    route::FanoutOptions all;
    all.outerRings = 0;
    Board every = board;
    every.vias.clear();
    every.tracks.clear();
    REQUIRE(route::fanout(every, 0, all).vias == 36);
    clean(every);

    done = route::fanout(board, 1);
    REQUIRE(done.kind == "row");
    REQUIRE(done.vias == 32);
    REQUIRE(done.notes.at(0).find("under the body") != std::string::npos);
    clean(board);
    // The vias of neighbours stand in two rows: no two of them closer than the rules allow.
    for (std::size_t i = 16; i < board.vias.size(); ++i) {
        for (std::size_t k = i + 1; k < board.vias.size(); ++k) {
            const double apart = std::hypot(static_cast<double>(board.vias[i].position.x - board.vias[k].position.x),
                                            static_cast<double>(board.vias[i].position.y - board.vias[k].position.y));
            REQUIRE(apart >= static_cast<double>(board.rules.viaDiameter + board.rules.clearance) - 1);
        }
    }
    // With vias wider than the rules let pass between the pads, only what fits is laid.
    Board coarse = board;
    coarse.vias.clear();
    coarse.tracks.clear();
    coarse.rules.clearance = fromMm(0.15);
    route::FanoutOptions big;
    big.viaDiameter = fromMm(0.6);
    big.viaDrill = fromMm(0.3);
    done = route::fanout(coarse, 1, big);
    REQUIRE(done.vias > 0);
    REQUIRE(done.vias < 32);
    REQUIRE(done.skipped == 32 - done.vias);
    clean(coarse);
    REQUIRE(route::fanout(coarse, 7).vias == 0);   // no such part
}

TEST_CASE("A track drawn by hand moves a via of another net aside, with the tracks that end on it") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    const int a = board.addNet("A"), b = board.addNet("B");
    // B comes down to a via at (20, 11) on the top and goes on on the bottom.
    Via via;
    via.net = b;
    via.position = {fromMm(20), fromMm(11)};
    via.diameter = fromMm(0.6);
    via.drill = fromMm(0.3);
    board.vias.push_back(via);
    board.tracks.push_back({b, 0, {fromMm(20), fromMm(20)}, via.position, fromMm(0.25)});
    board.tracks.push_back({b, 1, via.position, {fromMm(30), fromMm(11)}, fromMm(0.25)});
    // A new track of A along y = 10.4 passes too close to the via.
    const Point from = {fromMm(10), fromMm(10.4)}, to = {fromMm(30), fromMm(10.4)};
    REQUIRE_FALSE(route::trackIsClear(board, a, 0, from, to));
    const route::Shove pushed = route::shoveTracks(board, a, 0, from, to);
    REQUIRE(pushed.ok);
    CHECK(pushed.viasMoved == 1);
    REQUIRE(pushed.vias.size() == 1);
    const Point moved = pushed.vias[0].position;
    CHECK(moved.x == fromMm(20));   // straight up, away from the track
    CHECK(moved.y > fromMm(11));
    // Both tracks of B still end on it, and every piece of B runs along the eight directions.
    int ending = 0;
    for (const Track& t : pushed.tracks) {
        if (t.net != b) continue;
        ending += t.a == moved || t.b == moved;
        const Coord dx = std::abs(t.b.x - t.a.x), dy = std::abs(t.b.y - t.a.y);
        CHECK((dx == 0 || dy == 0 || std::abs(dx - dy) < 10));
    }
    CHECK(ending == 2);
    Board after = board;
    after.tracks = pushed.tracks;
    after.vias = pushed.vias;
    after.tracks.push_back({a, 0, from, to, after.trackWidthOf(a)});
    for (const drc::Violation& violation : drc::check(after).violations) {
        INFO(violation.message);
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
        CHECK(violation.type != "unconnected");
    }
    // A locked via stays: then nothing is pushed.
    Board locked = board;
    locked.vias[0].locked = true;
    CHECK_FALSE(route::shoveTracks(locked, a, 0, from, to).ok);
}

TEST_CASE("The autorouter routes a differential pair as a pair before the other nets") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(30));
    const int plus = board.addNet("USB_DP"), minus = board.addNet("USB_DM"), other = board.addNet("LED");
    board.rules.diffPairGap = fromMm(0.2);
    board.footprints.push_back(pairEnd("J1", 8, 15, plus, minus));
    board.footprints.push_back(pairEnd("J2", 52, 18, plus, minus));
    board.footprints.push_back(test::chip("R1", 30, 5, 90));
    board.footprints.back().pads[0].net = other;
    board.footprints.back().pads[1].net = 0;
    board.footprints.push_back(test::chip("R2", 30, 25, 90));
    board.footprints.back().pads[0].net = other;
    Board plain = board;
    const route::Result result = route::autoroute(board);
    REQUIRE(result.pairs == 1);
    REQUIRE(result.failed == 0);
    const DiffPair pair = findDiffPairs(board).at(0);
    REQUIRE(diffPairCoupling(board, pair, board.rules.diffPairGap).coupled > 30e6);
    for (const drc::Violation& violation : drc::check(board).violations) {
        INFO(violation.message);
        REQUIRE(violation.type != "clearance");
        REQUIRE(violation.type != "unconnected");
        REQUIRE(violation.type != "diff_pair_gap");
    }
    // Without it the two are routed one by one.
    route::Options single;
    single.pairs = false;
    REQUIRE(route::autoroute(plain, single).pairs == 0);
}

TEST_CASE("A laid track is dragged across itself: its neighbours slide along, a bend joins a pad, others are pushed") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    const int a = board.addNet("A"), b = board.addNet("B");
    board.footprints.push_back(test::testPoint("TP1", 5, 10));
    board.footprints.back().pads[0].net = a;
    board.footprints.push_back(test::testPoint("TP2", 25, 15));
    board.footprints.back().pads[0].net = a;
    board.tracks.push_back({a, 0, {fromMm(5), fromMm(10)}, {fromMm(10), fromMm(10)}, fromMm(0.25)});
    board.tracks.push_back({a, 0, {fromMm(10), fromMm(10)}, {fromMm(20), fromMm(10)}, fromMm(0.25)});
    board.tracks.push_back({a, 0, {fromMm(20), fromMm(10)}, {fromMm(25), fromMm(15)}, fromMm(0.25)});
    // Up by 2 mm; only the part across the track counts.
    route::Drag drag = route::dragTrack(board, 1, {fromMm(0.7), fromMm(2)});
    REQUIRE(drag.ok);
    Board after = board;
    after.tracks = drag.tracks;
    const Track& moved = after.tracks.back();
    CHECK(moved.a == Point{fromMm(12), fromMm(12)});   // a bend from the old corner, straight on was the track before
    CHECK(moved.b == Point{fromMm(22), fromMm(12)});   // the slanted track slid along its line
    CHECK(after.tracks.size() == 4);
    CHECK(std::any_of(after.tracks.begin(), after.tracks.end(), [&](const Track& t) { return t.a == Point{fromMm(10), fromMm(10)} && t.b == moved.a; }));
    CHECK(std::any_of(after.tracks.begin(), after.tracks.end(), [&](const Track& t) { return t.a == moved.b && t.b == Point{fromMm(25), fromMm(15)}; }));
    CHECK(findAirwires(after).empty());
    // B lies where the track goes: pushed aside, or the drag is refused without pushing.
    board.tracks.push_back({b, 0, {fromMm(3), fromMm(12.3)}, {fromMm(16), fromMm(12.3)}, fromMm(0.25)});
    board.tracks.push_back({b, 0, {fromMm(16), fromMm(12.3)}, {fromMm(16), fromMm(25)}, fromMm(0.25)});
    CHECK_FALSE(route::dragTrack(board, 1, {0, fromMm(2)}, false).ok);
    drag = route::dragTrack(board, 1, {0, fromMm(2)});
    REQUIRE(drag.ok);
    CHECK(drag.moved >= 1);
    after.tracks = drag.tracks;
    after.vias = drag.vias;
    for (const drc::Violation& violation : drc::check(after).violations) {
        INFO(violation.message);
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
        CHECK(violation.type != "unconnected");
    }
    // A locked track stays.
    board.tracks[1].locked = true;
    CHECK_FALSE(route::dragTrack(board, 1, {0, fromMm(2)}).ok);
}

TEST_CASE("An arc track is dragged by its middle, follows a dragged corner, and a pushed run keeps its arcs") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    const int a = board.addNet("A"), b = board.addNet("B");
    const auto clean = [](const Board& checked) {
        for (const drc::Violation& violation : drc::check(checked).violations) {
            INFO(violation.message);
            CHECK(violation.type != "clearance");
            CHECK(violation.type != "short");
        }
    };
    // A: straight, an arc, straight.
    board.tracks.push_back({a, 0, {fromMm(5), fromMm(10)}, {fromMm(10), fromMm(10)}, fromMm(0.25)});
    Track arc{a, 0, {fromMm(10), fromMm(10)}, {fromMm(20), fromMm(10)}, fromMm(0.25)};
    arc.bow = fromMm(2);
    arc.id = 7;
    board.tracks.push_back(arc);
    board.tracks.push_back({a, 0, {fromMm(20), fromMm(10)}, {fromMm(25), fromMm(10)}, fromMm(0.25)});
    const Point middle = arcMiddle(arc.a, arc.b, arc.bow);
    // Dragged by its middle 1 mm further out: its ends stay, it bows out 3 mm.
    const Coord sign = middle.y > fromMm(10) ? 1 : -1;
    route::Drag drag = route::dragTrack(board, 1, {fromMm(0.3), sign * fromMm(1)});
    REQUIRE(drag.ok);
    const Track& bent = drag.tracks.back();
    CHECK(bent.a == arc.a);
    CHECK(bent.b == arc.b);
    CHECK(std::abs(bent.bow) == fromMm(3));
    CHECK(bent.id == 7);
    CHECK(drag.tracks.size() == board.tracks.size());
    // Dragged across to the other side: it bows the other way; never past a half circle.
    drag = route::dragTrack(board, 1, {0, -sign * fromMm(3)});
    REQUIRE(drag.ok);
    CHECK((drag.tracks.back().bow > 0) != (arc.bow > 0));
    drag = route::dragTrack(board, 1, {0, sign * fromMm(30)});
    REQUIRE(drag.ok);
    CHECK(std::abs(drag.tracks.back().bow) == fromMm(5));
    // The corner between the first straight track and the arc dragged: the arc stretches with its bow, no bend.
    drag = route::dragCorner(board, 0, true, {fromMm(9), fromMm(12)});
    REQUIRE(drag.ok);
    {
        const auto found = std::find_if(drag.tracks.begin(), drag.tracks.end(), [&](const Track& t) { return t.bow != 0; });
        REQUIRE(found != drag.tracks.end());
        CHECK(found->a == Point{fromMm(9), fromMm(12)});
        CHECK(found->b == arc.b);
        CHECK(found->bow == arc.bow);
        CHECK(drag.tracks.size() == board.tracks.size() + 1);   // the straight one takes a bend, the arc none
    }
    // B runs past the arc; a track of A laid near it pushes B, and B's arc away from the push stays an arc.
    Board pushed;
    pushed.setRectangularOutline(fromMm(60), fromMm(40));
    const int p = pushed.addNet("P"), q = pushed.addNet("Q");
    pushed.tracks.push_back({q, 0, {fromMm(5), fromMm(20)}, {fromMm(20), fromMm(20)}, fromMm(0.25)});
    Track far{q, 0, {fromMm(20), fromMm(20)}, {fromMm(30), fromMm(20)}, fromMm(0.25)};
    far.bow = fromMm(2);
    pushed.tracks.push_back(far);
    pushed.tracks.push_back({q, 0, {fromMm(30), fromMm(20)}, {fromMm(45), fromMm(20)}, fromMm(0.25)});
    const route::Shove shove = route::shoveTracks(pushed, p, 0, {fromMm(8), fromMm(19.6)}, {fromMm(14), fromMm(19.6)}, fromMm(0.25));
    REQUIRE(shove.ok);
    CHECK(shove.moved >= 1);
    const auto arcs = std::count_if(shove.tracks.begin(), shove.tracks.end(), [&](const Track& t) { return t.net == q && t.bow == far.bow; });
    CHECK(arcs == 1);
    Board after = pushed;
    after.tracks = shove.tracks;
    after.tracks.push_back({p, 0, {fromMm(8), fromMm(19.6)}, {fromMm(14), fromMm(19.6)}, fromMm(0.25)});
    clean(after);
    // A push right at the arc, from either side: the arc itself is the bent part, and nothing is left too near.
    const Point top = arcMiddle(far.a, far.b, far.bow);
    for (const Coord away : {fromMm(0.3), fromMm(-0.3)}) {
        const Point from{top.x - fromMm(1), top.y + away}, to{top.x + fromMm(1), top.y + away};
        const route::Shove atArc = route::shoveTracks(pushed, p, 0, from, to, fromMm(0.25));
        REQUIRE(atArc.ok);
        Board done = pushed;
        done.tracks = atArc.tracks;
        done.tracks.push_back({p, 0, from, to, fromMm(0.25)});
        clean(done);
        CHECK(std::none_of(done.tracks.begin(), done.tracks.end(), [&](const Track& t) { return t.bow != 0 && t.bow != far.bow; }));
    }
    // A via at the end of an arc steps aside: the arc stretches to it and stays one arc.
    Board stepped;
    stepped.setRectangularOutline(fromMm(60), fromMm(40));
    const int one = stepped.addNet("P"), two = stepped.addNet("Q");
    Track toVia{two, 0, {fromMm(10), fromMm(20)}, {fromMm(20), fromMm(20)}, fromMm(0.25)};
    toVia.bow = fromMm(-2);
    stepped.tracks.push_back(toVia);
    stepped.tracks.push_back({two, 1, {fromMm(20), fromMm(20)}, {fromMm(30), fromMm(20)}, fromMm(0.25)});
    stepped.vias.push_back({two, {fromMm(20), fromMm(20)}, fromMm(0.6), fromMm(0.3)});
    const route::Shove aside = route::shoveTracks(stepped, one, 0, {fromMm(19.5), fromMm(20.5)}, {fromMm(26), fromMm(20.5)}, fromMm(0.25));
    REQUIRE(aside.ok);
    CHECK_FALSE(aside.vias[0].position == Point{fromMm(20), fromMm(20)});
    CHECK(std::count_if(aside.tracks.begin(), aside.tracks.end(), [&](const Track& t) { return t.layer == 0; }) == 1);
    CHECK(aside.tracks[0].bow == toVia.bow);
    CHECK(aside.tracks[0].a == toVia.a);
    CHECK(aside.tracks[0].b == aside.vias[0].position);
    stepped.tracks = aside.tracks;
    stepped.vias = aside.vias;
    stepped.tracks.push_back({one, 0, {fromMm(19.5), fromMm(20.5)}, {fromMm(26), fromMm(20.5)}, fromMm(0.25)});
    clean(stepped);
    (void)b;
}

namespace {

// A ball grid of n x n balls at this pitch, each ball its own net (names A1, B2 ...).
Footprint ballGrid(Board& board, const std::string& reference, double x, double y, int n, double pitch, double ball) {
    Footprint bga;
    bga.reference = reference;
    bga.position = {fromMm(x), fromMm(y)};
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            Pad pad;
            pad.name = std::string(1, static_cast<char>('A' + j)) + std::to_string(i + 1);
            pad.shape = PadShape::Circle;
            pad.width = pad.height = fromMm(ball);
            pad.offset = {fromMm((i - (n - 1) / 2.0) * pitch), fromMm((j - (n - 1) / 2.0) * pitch)};
            pad.net = board.addNet(reference + "_" + pad.name);
            bga.pads.push_back(pad);
        }
    }
    return bga;
}

// Clean but for what a fan-out leaves on purpose: balls not joined yet, and fine balls whose paste opening
// is small for a stencil (a matter of the stencil, not of the fan-out).
void fannedClean(const Board& board) {
    for (const drc::Violation& violation : drc::check(board).violations) {
        if (violation.type == "unconnected" || violation.type == "paste_ratio" || violation.type == "dangling_track") continue;
        INFO(violation.type << ": " << violation.message);
        REQUIRE(false);
    }
}

Board fourLayers(double width, double height) {
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(width), fromMm(height));
    setStackup(board, defaultStackup(4, fromMm(1.6)));
    board.rules.clearance = fromMm(0.1);
    board.rules.minTrackWidth = fromMm(0.1);
    board.rules.trackWidth = fromMm(0.1);
    board.rules.viaDiameter = fromMm(0.45);
    board.rules.viaDrill = fromMm(0.2);
    board.rules.microViaDiameter = fromMm(0.25);
    board.rules.microViaDrill = fromMm(0.1);
    return board;
}

}  // namespace

TEST_CASE("A fine BGA gets micro vias in its balls, a QFN thermal vias in its pad: all inside the rules") {
    // 0.5 mm balls of 0.3 mm (as NXP's VFBGA184): a via of 0.45 mm cannot stand between four balls.
    Board board = fourLayers(30, 20);
    board.footprints.push_back(ballGrid(board, "U1", 10, 10, 6, 0.5, 0.3));
    route::FanoutResult done = route::fanout(board, 0);
    REQUIRE(done.kind == "bga");
    REQUIRE(done.vias == 0);
    REQUIRE(done.skipped == 16);

    // A micro via in each inner ball, from the top to the first inner layer, no track.
    route::FanoutOptions micro;
    micro.viaInPad = true;
    micro.microVias = true;
    done = route::fanout(board, 0, micro);
    REQUIRE(done.vias == 16);
    REQUIRE(done.tracks == 0);
    REQUIRE(board.tracks.empty());
    for (const Via& via : board.vias) {
        REQUIRE(via.from == 0);
        REQUIRE(via.to == 1);
        REQUIRE(viaIsMicro(board, via));
        REQUIRE(via.diameter == fromMm(0.25));
        const Footprint& part = board.footprints[0];
        REQUIRE(std::any_of(part.pads.begin(), part.pads.end(), [&](const Pad& pad) { return padPosition(part, pad) == via.position && pad.net == via.net; }));
    }
    REQUIRE(std::any_of(done.notes.begin(), done.notes.end(), [](const std::string& note) { return note.find("fill and cap") != std::string::npos; }));
    fannedClean(board);
    // The board house is told: a file of notes beside the drill files.
    {
        const auto files = io::fabricationFiles(board, "bga");
        REQUIRE(files.count("bga-via-notes.txt") == 1);
        const std::string& notes = files.at("bga-via-notes.txt");
        CHECK(notes.find("Vias in pads: 16. Fill them and cap them flat (IPC-4761 type VII)") != std::string::npos);
        CHECK(notes.find("16 x drill 0.100 mm") != std::string::npos);
        CHECK(notes.find("Micro vias from F.Cu to In1.Cu: 16, laser drilled") != std::string::npos);
        REQUIRE(files.count("bga-PTH-F_Cu-In1_Cu.drl") == 1);
    }

    // A via wider than the ball is not put into it; on two layers there are no micro vias.
    Board wide = fourLayers(30, 20);
    wide.footprints.push_back(ballGrid(wide, "U1", 10, 10, 6, 0.5, 0.3));
    route::FanoutOptions through;
    through.viaInPad = true;
    done = route::fanout(wide, 0, through);
    REQUIRE(done.vias == 0);
    REQUIRE(std::any_of(done.notes.begin(), done.notes.end(), [](const std::string& note) { return note.find("narrower than the via") != std::string::npos; }));
    Board two = wide;
    two.copperLayers = 2;
    setStackup(two, defaultStackup(2, fromMm(1.6)));
    done = route::fanout(two, 0, micro);
    REQUIRE(done.vias == 0);
    REQUIRE(done.notes.front().find("more than two layers") != std::string::npos);

    // The router's own fan-out picks the micro vias here, and dog bones where vias fit (0.8 mm balls).
    Board both = fourLayers(40, 20);
    both.footprints.push_back(ballGrid(both, "U1", 10, 10, 6, 0.5, 0.3));
    both.footprints.push_back(ballGrid(both, "U2", 28, 10, 6, 0.8, 0.4));
    done = route::fanoutForRouting(both, 0);
    REQUIRE(done.vias == 16);
    REQUIRE(done.notes.front().find("micro via in each ball") != std::string::npos);
    done = route::fanoutForRouting(both, 1);
    REQUIRE(done.vias == 16);
    REQUIRE(done.tracks == 16);
    {
        // Dog bones are vias beside the balls: nothing to tell beyond the micro vias of U1.
        Board bones = fourLayers(40, 20);
        bones.footprints.push_back(ballGrid(bones, "U2", 28, 10, 6, 0.8, 0.4));
        route::fanoutForRouting(bones, 0);
        REQUIRE(!bones.vias.empty());
        REQUIRE(io::fabricationFiles(bones, "b").count("b-via-notes.txt") == 0);
    }
    REQUIRE(route::isBallGrid(both, 1));
    fannedClean(both);

    // Thermal vias: a grid inside the pad under a QFN, through the board, each well inside the pad.
    Board qfn = fourLayers(30, 20);
    Footprint part;
    part.reference = "U3";
    part.position = {fromMm(15), fromMm(10)};
    for (int side = 0; side < 4; ++side) {
        for (int k = 0; k < 6; ++k) {
            Pad pad;
            pad.name = std::to_string(side * 6 + k + 1);
            const double along = (k - 2.5) * 0.5;
            pad.width = side % 2 == 0 ? fromMm(0.8) : fromMm(0.25);
            pad.height = side % 2 == 0 ? fromMm(0.25) : fromMm(0.8);
            pad.offset = side == 0 ? Point{fromMm(2.4), fromMm(along)} : side == 1 ? Point{fromMm(along), fromMm(2.4)}
                       : side == 2 ? Point{fromMm(-2.4), fromMm(along)} : Point{fromMm(along), fromMm(-2.4)};
            part.pads.push_back(pad);
        }
    }
    Pad under;
    under.name = "25";
    under.width = under.height = fromMm(3.0);
    under.net = qfn.addNet("GND");
    part.pads.push_back(under);
    qfn.footprints.push_back(part);
    route::FanoutOptions heat;
    heat.thermalVias = true;
    heat.thermalPitch = fromMm(1.0);
    done = route::fanout(qfn, 0, heat);
    REQUIRE(done.thermalVias == 9);   // 3 x 3 at 1 mm in a pad of 3 mm, vias of 0.45 mm
    REQUIRE(done.vias == 9);
    for (const Via& via : qfn.vias) {
        REQUIRE(via.net == under.net);
        REQUIRE(viaIsThrough(qfn, via));
        REQUIRE(std::abs(toMm(via.position.x) - 15) + 0.225 <= 1.5 + 1e-9);
        REQUIRE(std::abs(toMm(via.position.y) - 10) + 0.225 <= 1.5 + 1e-9);
    }
    fannedClean(qfn);
}

TEST_CASE("The autorouter fans a fine BGA out by itself and routes its balls through the micro vias") {
    Board board = fourLayers(30, 20);
    board.footprints.push_back(ballGrid(board, "U1", 8, 10, 4, 0.5, 0.3));
    // Each ball goes to a test point of its own on the right.
    std::vector<int> balls;
    for (const Pad& pad : board.footprints[0].pads) balls.push_back(pad.net);
    for (std::size_t i = 0; i < balls.size(); ++i) {
        board.footprints.push_back(test::testPoint("TP" + std::to_string(i + 1), 24, 3 + static_cast<double>(i) * 0.9, 0.5));
        board.footprints.back().pads[0].net = balls[i];
    }
    REQUIRE(findAirwires(board).size() == 16);
    route::Options options;
    options.grid = fromMm(0.05);
    const route::Result result = route::autoroute(board, options);
    INFO((result.fanoutNotes.empty() ? std::string() : result.fanoutNotes.front()));
    REQUIRE(result.fanoutVias == 4);   // the 2 x 2 inside the outer ring
    REQUIRE(result.fanoutNotes.front().find("micro via in each ball") != std::string::npos);
    for (const route::NetResult& net : result.nets) {
        if (!net.routed) UNSCOPED_INFO(board.nets[static_cast<std::size_t>(net.net)].name << ": " << net.reason);
    }
    REQUIRE(result.failed == 0);
    REQUIRE(findAirwires(board).empty());
    fannedClean(board);
    // The inner balls leave on the first inner layer, where their micro vias come down.
    for (const Via& via : board.vias) {
        if (!viaIsMicro(board, via)) continue;
        REQUIRE(std::any_of(board.tracks.begin(), board.tracks.end(), [&](const Track& track) { return track.net == via.net && track.layer == 1; }));
    }
    // Without its own fan-out the router does not lay those vias.
    Board plain = fourLayers(30, 20);
    plain.footprints = board.footprints;
    plain.nets = board.nets;
    route::Options without = options;
    without.fanout = false;
    REQUIRE(route::autoroute(plain, without).fanoutVias == 0);
}

TEST_CASE("Finished tracks are straightened at 45 degree steps and never longer and keep out of keepouts and cutouts") {
    const auto make = [] {
        Board board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        board.copperLayers = 1;
        board.footprints = {test::chip("R1", 5, 6), test::chip("R2", 33, 23)};
        test::connect(board, "A", "R1", "2");
        test::connect(board, "A", "R2", "1");
        // A keepout and a cutout in the way: the way winds round them.
        Keepout keepout;
        keepout.layer = 0;
        keepout.outline = {{fromMm(12), fromMm(4)}, {fromMm(18), fromMm(4)}, {fromMm(18), fromMm(20)}, {fromMm(12), fromMm(20)}};
        board.keepouts.push_back(keepout);
        board.cutouts.push_back({{fromMm(22), fromMm(12)}, {fromMm(28), fromMm(12)}, {fromMm(28), fromMm(28)}, {fromMm(22), fromMm(28)}});
        return board;
    };
    const auto length = [](const Board& board) {
        double sum = 0;
        for (const Track& track : board.tracks) sum += std::hypot(static_cast<double>(track.a.x - track.b.x), static_cast<double>(track.a.y - track.b.y));
        return sum;
    };
    Board rough = make(), smooth = make();
    route::Options plain;
    plain.smooth = false;
    REQUIRE(route::autoroute(rough, plain).routed == 1);
    REQUIRE(route::autoroute(smooth).routed == 1);
    requireClean(smooth);
    CHECK(smooth.tracks.size() <= rough.tracks.size());
    CHECK(length(smooth) <= length(rough) + 1);
    for (const Track& track : smooth.tracks) {
        const Coord dx = std::abs(track.b.x - track.a.x), dy = std::abs(track.b.y - track.a.y);
        // At 0, 45 or 90 degrees, but for the short pieces from a pad to the grid.
        if (std::hypot(static_cast<double>(dx), static_cast<double>(dy)) > static_cast<double>(fromMm(0.2))) {
            CHECK((dx == 0 || dy == 0 || dx == dy));
        }
    }
}

TEST_CASE("Tracks go through an area that keeps out only vias or poured copper") {
    const auto make = [](bool keepTracks) {
        Board board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        board.footprints = {test::chip("R1", 5, 15), test::chip("R2", 35, 15)};
        test::connect(board, "A", "R1", "2");
        test::connect(board, "A", "R2", "1");
        Keepout keepout;
        keepout.outline = {{fromMm(15), fromMm(-1)}, {fromMm(25), fromMm(-1)}, {fromMm(25), fromMm(31)}, {fromMm(15), fromMm(31)}};   // across the whole board
        keepout.tracks = keepTracks;
        board.keepouts.push_back(keepout);
        return board;
    };
    Board open = make(false), closed = make(true);
    REQUIRE(route::autoroute(open).routed == 1);
    REQUIRE(ctrlboard::drc::check(open).violations.empty());
    // Straight across, no via in the area.
    double length = 0;
    for (const Track& track : open.tracks) length += std::hypot(static_cast<double>(track.a.x - track.b.x), static_cast<double>(track.a.y - track.b.y));
    REQUIRE(length < fromMm(31));
    for (const Via& via : open.vias) REQUIRE((via.position.x < fromMm(15) || via.position.x > fromMm(25)));
    // Kept out: across the whole height there is no way on any layer.
    REQUIRE(route::autoroute(closed).routed == 0);
}

TEST_CASE("Stairs and jogs of a track are straightened without coming closer to other copper") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    board.footprints = {test::chip("R1", 5, 10), test::chip("R2", 35, 20)};
    test::connect(board, "A", "R1", "2");
    test::connect(board, "A", "R2", "1");
    const int a = board.findNet("A");
    const Point start = padPosition(board.footprints[0], board.footprints[0].pads[1]);
    const Point end = padPosition(board.footprints[1], board.footprints[1].pads[0]);
    // A stair of little steps from one pad to the other, as a grid leaves it.
    std::vector<Point> points{start};
    Point at = start;
    while (at.x < end.x - fromMm(1) || at.y < end.y) {
        if (at.x < end.x - fromMm(1)) at.x += fromMm(1);
        points.push_back(at);
        if (at.y < end.y) {
            at.y = std::min(end.y, at.y + fromMm(0.5));
            points.push_back(at);
        }
    }
    points.push_back(end);
    std::vector<std::size_t> made;
    for (std::size_t k = 1; k < points.size(); ++k) {
        if (points[k] == points[k - 1]) continue;
        made.push_back(board.tracks.size());
        board.tracks.push_back({a, 0, points[k - 1], points[k], fromMm(0.25)});
    }
    // A track of another net drawn by hand, close to where a straight track would go.
    const int b = board.addNet("B");
    board.tracks.push_back({b, 0, {fromMm(18), fromMm(13)}, {fromMm(22), fromMm(17)}, fromMm(0.25)});
    const auto length = [&](const Board& on) {
        double sum = 0;
        for (const Track& track : on.tracks) {
            if (track.net == a) sum += std::hypot(static_cast<double>(track.a.x - track.b.x), static_cast<double>(track.a.y - track.b.y));
        }
        return sum;
    };
    const std::size_t before = board.tracks.size();
    const double longBefore = length(board);
    const int fewer = route::straighten(board, made);
    CHECK(fewer > 10);
    CHECK(board.tracks.size() + static_cast<std::size_t>(fewer) == before);
    CHECK(length(board) <= longBefore + 1);
    CHECK(firstProblem(board).empty());
    CHECK(findAirwires(board).empty());
    for (const Track& track : board.tracks) {
        const Coord dx = std::abs(track.b.x - track.a.x), dy = std::abs(track.b.y - track.a.y);
        CHECK((dx == 0 || dy == 0 || dx == dy));
    }
    // The track by hand is where it was.
    CHECK(std::count_if(board.tracks.begin(), board.tracks.end(), [&](const Track& track) { return track.net == b; }) == 1);
}

TEST_CASE("A pair is folded where the mouse asks, its length shared by several stretches, and others are pushed aside") {
    const auto lengthOf = [](const Board& on, int p, int n) { return (netLength(on, p) + netLength(on, n)) / 2; };
    const auto clean = [](const Board& checked) {
        for (const drc::Violation& violation : drc::check(checked).violations) {
            INFO(violation.message);
            CHECK(violation.type != "clearance");
            CHECK(violation.type != "short");
        }
    };
    Board board;
    board.setRectangularOutline(fromMm(80), fromMm(40));
    const int p = board.addNet("CLK_P"), n = board.addNet("CLK_N"), other = board.addNet("X");
    const auto lay = [&](Board& on, int net, double x1, double y1, double x2, double y2) {
        on.tracks.push_back({net, 0, {fromMm(x1), fromMm(y1)}, {fromMm(x2), fromMm(y2)}, fromMm(0.2)});
    };
    lay(board, p, 5, 20, 45, 20);
    lay(board, n, 5, 19.6, 45, 19.6);
    CHECK(route::pairPartner(board, 0) == 1);
    const Coord target = static_cast<Coord>(std::llround(lengthOf(board, p, n) + 6e6));
    // Above the pair near its left end, then below near its right end: the bumps stand there.
    for (const int side : {1, -1}) {
        Board asked = board;
        const double at = side > 0 ? 8e6 : 32e6;
        const route::TuneResult tuned = route::tunePairLengthAt(asked, 0, target, fromMm(3), 0, route::Corners::Cut, side, at);
        INFO(tuned.reason);
        REQUIRE(tuned.done);
        CHECK(std::abs(lengthOf(asked, p, n) - static_cast<double>(target)) < 5000);
        double low = 1e300, high = -1e300;
        for (const Track& track : asked.tracks) {
            for (const Point end : {track.a, track.b}) {
                if (side > 0 ? end.y > fromMm(20.5) : end.y < fromMm(19.1)) low = std::min(low, toMm(end.x)), high = std::max(high, toMm(end.x));
                CHECK((side > 0 ? end.y >= fromMm(19.5) : end.y <= fromMm(20.1)));
            }
        }
        CHECK((side > 0 ? high < 20 : low > 25));
        clean(asked);
    }
    // A track of another net above it: no room without pushing, room with it.
    Board tight = board;
    lay(tight, other, 2, 21.2, 60, 21.2);
    Board stays = tight;
    CHECK_FALSE(route::tunePairLengthAt(stays, 0, target, fromMm(3), 0, route::Corners::Cut, 1, 20e6, false).done);
    CHECK(stays.tracks.size() == tight.tracks.size());
    const route::TuneResult pushed = route::tunePairLengthAt(tight, 0, target, fromMm(3), 0, route::Corners::Cut, 1, 20e6, true);
    INFO(pushed.reason);
    REQUIRE(pushed.done);
    CHECK(pushed.pushed >= 1);
    CHECK(findAirwires(tight).empty());
    clean(tight);
    // The same for one track alone.
    Board single;
    single.setRectangularOutline(fromMm(80), fromMm(40));
    const int a = single.addNet("A"), b = single.addNet("B");
    lay(single, a, 5, 20, 45, 20);
    lay(single, b, 2, 20.8, 60, 20.8);
    CHECK_FALSE(route::tuneLengthAt(single, 0, fromMm(45), fromMm(2), 0, route::Corners::Cut, 1, 20e6).done);
    const route::TuneResult one = route::tuneLengthAt(single, 0, fromMm(45), fromMm(2), 0, route::Corners::Cut, 1, 20e6, true);
    REQUIRE(one.done);
    CHECK(one.pushed >= 1);
    CHECK(std::abs(netLength(single, a) - 45e6) < 5000);
    clean(single);
    // More than one stretch holds: a pair round a corner shares it between both.
    Board bent;
    bent.setRectangularOutline(fromMm(80), fromMm(60));
    const int bp = bent.addNet("D_P"), bn = bent.addNet("D_N");
    lay(bent, bp, 10, 10, 20, 10);
    lay(bent, bp, 20, 10, 20, 20);
    lay(bent, bn, 10, 9.6, 20.4, 9.6);
    lay(bent, bn, 20.4, 9.6, 20.4, 20);
    const Coord more = static_cast<Coord>(std::llround(lengthOf(bent, bp, bn) + 13e6));
    CHECK_FALSE(Board(bent).tracks.empty());
    {
        Board once = bent;
        CHECK_FALSE(route::tunePairLengthAt(once, 0, more, fromMm(2), 0, route::Corners::Cut, 0, -1).done);
    }
    const route::TuneResult shared = route::tunePairLength(bent, 0, more, fromMm(2));
    INFO(shared.reason);
    REQUIRE(shared.done);
    CHECK(std::abs(lengthOf(bent, bp, bn) - static_cast<double>(more)) < 5000);
    clean(bent);
}

TEST_CASE("Straightening moves a via that only joins two tracks, and leaves arcs, locked and pair vias alone") {
    const auto make = [](const std::string& net) {
        Board board;
        board.setRectangularOutline(fromMm(40), fromMm(30));
        board.footprints = {test::chip("R1", 5, 5), test::chip("R2", 35, 5)};
        board.footprints[1].side = Side::Back;
        test::connect(board, net, "R1", "2");
        test::connect(board, net, "R2", "1");
        const int a = board.findNet(net);
        const Point start = padPosition(board.footprints[0], board.footprints[0].pads[1]), end = padPosition(board.footprints[1], board.footprints[1].pads[0]);
        // Far up to a via and back down on the other side.
        const Point via{fromMm(20), fromMm(20)};
        board.tracks.push_back({a, 0, start, {start.x, via.y}, fromMm(0.25)});
        board.tracks.push_back({a, 0, {start.x, via.y}, via, fromMm(0.25)});
        board.tracks.push_back({a, 1, via, {end.x, via.y}, fromMm(0.25)});
        board.tracks.push_back({a, 1, {end.x, via.y}, end, fromMm(0.25)});
        board.vias.push_back({a, via, fromMm(0.6), fromMm(0.3)});
        return board;
    };
    const auto length = [](const Board& on) {
        double sum = 0;
        for (const Track& track : on.tracks) sum += trackLength(track);
        return sum;
    };
    const auto all = [](const Board& on) {
        std::vector<std::size_t> list(on.tracks.size());
        for (std::size_t i = 0; i < list.size(); ++i) list[i] = i;
        return list;
    };
    Board board = make("A");
    REQUIRE(findAirwires(board).empty());
    const double before = length(board);
    int moved = 0;
    route::straighten(board, all(board), &moved);
    CHECK(moved == 1);
    CHECK(length(board) < before * 0.6);        // across instead of up and down (around the near pad of R2)
    CHECK(findAirwires(board).empty());
    CHECK(firstProblem(board).empty());
    for (const Track& track : board.tracks) {
        const Coord dx = std::abs(track.b.x - track.a.x), dy = std::abs(track.b.y - track.a.y);
        CHECK((dx == 0 || dy == 0 || dx == dy));
    }
    // Once more there is nothing left to do.
    route::straighten(board, all(board), &moved);
    CHECK(moved == 0);
    // Something in the straight way: the via goes to where there is room, and all rules are kept.
    Board blocked = make("A");
    const int b = blocked.addNet("B");
    for (int layer : {0, 1}) blocked.tracks.push_back({b, layer, {fromMm(20), fromMm(1)}, {fromMm(20), fromMm(9)}, fromMm(0.25)});
    std::vector<std::size_t> own = {0, 1, 2, 3};
    route::straighten(blocked, own, &moved);
    CHECK(moved == 1);
    CHECK(length(blocked) < length(make("A")) + 2 * 8e6);
    CHECK(findAirwires(blocked).empty());
    CHECK(firstProblem(blocked).empty());
    // Locked, or of a pair: it stays.
    Board locked = make("A");
    locked.vias[0].locked = true;
    route::straighten(locked, all(locked), &moved);
    CHECK(moved == 0);
    Board pair = make("USB_P");
    pair.addNet("USB_N");
    route::straighten(pair, all(pair), &moved);
    CHECK(moved == 0);
    CHECK(pair.vias[0].position == Point{fromMm(20), fromMm(20)});
    // An arc between straight tracks stays an arc, and its neighbours keep their group.
    Board bent;
    bent.setRectangularOutline(fromMm(40), fromMm(30));
    const int n = bent.addNet("N");
    bent.tracks.push_back({n, 0, {fromMm(5), fromMm(5)}, {fromMm(7), fromMm(5)}, fromMm(0.25)});
    bent.tracks.push_back({n, 0, {fromMm(7), fromMm(5)}, {fromMm(9), fromMm(7)}, fromMm(0.25)});
    bent.tracks.push_back({n, 0, {fromMm(9), fromMm(7)}, {fromMm(9), fromMm(5)}, fromMm(0.25)});
    bent.tracks.push_back({n, 0, {fromMm(9), fromMm(5)}, {fromMm(15), fromMm(5)}, fromMm(0.25)});
    for (Track& track : bent.tracks) track.group = 3;
    Track arc{n, 0, {fromMm(15), fromMm(5)}, {fromMm(20), fromMm(10)}, fromMm(0.25)};
    arc.bow = fromMm(-1);
    bent.tracks.push_back(arc);
    CHECK(route::straighten(bent, all(bent)) == 3);
    REQUIRE(bent.tracks.size() == 2);
    CHECK(std::count_if(bent.tracks.begin(), bent.tracks.end(), [&](const Track& t) { return t.bow == arc.bow && t.a == arc.a && t.b == arc.b; }) == 1);
    CHECK(std::count_if(bent.tracks.begin(), bent.tracks.end(), [](const Track& t) { return t.group == 3; }) == 1);
}

TEST_CASE("The conductors of one net are the same whether found for that net or for the whole board") {
    const Board board = io::loadBoard(std::string(CTRLBOARD_TEST_DATA) + "/../../examples/ctrl32-eval/ctrl32-eval-s3.ctrlboard");
    const Connectivity all = findConnectivity(board);
    for (int net = 1; net < static_cast<int>(board.nets.size()); net += 7) {
        const Connectivity one = findConnectivity(board, net);
        REQUIRE(one.items.size() == all.items.size());
        for (std::size_t i = 0; i < all.items.size(); ++i) {
            if (all.items[i].net == net) CHECK(one.group[i] == all.group[i]);
        }
    }
}

TEST_CASE("The autorouter uses the blind vias of the rules where through vias have no room") {
    // Four layers. The front is cut by a wall of keepout across the board, the two lower layers are kept
    // free of copper everywhere: no through via has room, a blind via from the front to In1 does.
    const auto make = [](std::vector<std::pair<int, int>> spans) {
        Board board;
        board.copperLayers = 4;
        board.setRectangularOutline(fromMm(30), fromMm(20));
        board.footprints = {test::testPoint("A", 5, 10), test::testPoint("B", 25, 10)};
        test::connect(board, "SIG", "A", "1");
        test::connect(board, "SIG", "B", "1");
        const auto area = [&](int layer, double x0, double y0, double x1, double y1) {
            Keepout keepout;
            keepout.layer = layer;
            keepout.outline = {{fromMm(x0), fromMm(y0)}, {fromMm(x1), fromMm(y0)}, {fromMm(x1), fromMm(y1)}, {fromMm(x0), fromMm(y1)}};
            board.keepouts.push_back(keepout);
        };
        area(0, 14, -1, 16, 21);
        area(2, -1, -1, 31, 21);
        area(3, -1, -1, 31, 21);
        board.rules.microViaDiameter = fromMm(0.3);
        board.rules.microViaDrill = fromMm(0.15);
        board.rules.minViaDrill = fromMm(0.15);
        board.rules.viaSpans = std::move(spans);
        return board;
    };
    Board blind = make({{0, 1}, {1, 2}});
    const route::Result result = route::autoroute(blind);
    REQUIRE(result.failed == 0);
    REQUIRE(blind.vias.size() == 2);
    for (const Via& via : blind.vias) {
        CHECK(viaFirstLayer(blind, via) == 0);
        CHECK(viaLastLayer(blind, via) == 1);
        CHECK(via.diameter == fromMm(0.3));   // between neighbouring layers: a micro via
        CHECK(via.drill == fromMm(0.15));
    }
    requireClean(blind);
    // Saved and read again, the spans stay.
    const std::string path = (std::filesystem::temp_directory_path() / "ctrlboard-via-spans.ctrlboard").string();
    io::saveBoard(blind, path);
    const Board again = io::loadBoard(path);
    CHECK(again.rules.viaSpans == std::vector<std::pair<int, int>>{{0, 1}, {1, 2}});
    std::filesystem::remove(path);

    // Without blind vias, or with one only through a layer kept free, there is no way.
    Board through = make({});
    CHECK(route::autoroute(through).failed == 1);
    Board deep = make({{0, 2}});
    CHECK(route::autoroute(deep).failed == 1);
    Board off = make({{0, 1}});
    route::Options noBlind;
    noBlind.blindVias = false;
    CHECK(route::autoroute(off, noBlind).failed == 1);

    // A blind via between layers the rules do not list is reported; listed, it is not.
    Board check = make({{0, 1}});
    Via buried{check.findNet("SIG"), {fromMm(10), fromMm(5)}, fromMm(0.6), fromMm(0.3)};
    setViaLayers(check, buried, 1, 2);
    check.vias.push_back(buried);
    const auto spans = [](const Board& b) {
        const drc::Report report = drc::check(b);
        return std::count_if(report.violations.begin(), report.violations.end(), [](const drc::Violation& v) { return v.type == "via_span"; });
    };
    CHECK(spans(check) == 1);
    check.rules.viaSpans.push_back({1, 2});
    CHECK(spans(check) == 0);
    check.rules.viaSpans.clear();   // none listed: any
    CHECK(spans(check) == 0);
}

TEST_CASE("Corners of tracks are rounded where the rules allow") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    const int a = board.addNet("A"), b = board.addNet("B");
    // An L of A: (5,5)-(20,5)-(20,20); a Z of A with a 45-degree piece; a lone track of B.
    board.tracks.push_back({a, 0, {fromMm(5), fromMm(5)}, {fromMm(20), fromMm(5)}, fromMm(0.25)});
    board.tracks.push_back({a, 0, {fromMm(20), fromMm(5)}, {fromMm(20), fromMm(20)}, fromMm(0.25)});
    board.tracks.push_back({a, 0, {fromMm(5), fromMm(25)}, {fromMm(10), fromMm(25)}, fromMm(0.25)});
    board.tracks.push_back({a, 0, {fromMm(10), fromMm(25)}, {fromMm(13), fromMm(22)}, fromMm(0.25)});
    board.tracks.push_back({b, 0, {fromMm(30), fromMm(5)}, {fromMm(30), fromMm(20)}, fromMm(0.25)});
    Board rounded = board;
    std::vector<std::size_t> all(rounded.tracks.size());
    std::iota(all.begin(), all.end(), 0);
    CHECK(route::roundCorners(rounded, all, fromMm(2)) == 2);
    // The L: no corner at (20,5) any more; the arc starts 2 mm before it and ends 2 mm after it, its
    // middle 2 * (sqrt 2 - 1) mm inside the old corner.
    const auto touches = [&](Point p) {
        return std::any_of(rounded.tracks.begin(), rounded.tracks.end(), [&](const Track& t) { return t.a == p || t.b == p; });
    };
    CHECK_FALSE(touches({fromMm(20), fromMm(5)}));
    CHECK(touches({fromMm(18), fromMm(5)}));
    CHECK(touches({fromMm(20), fromMm(7)}));
    double nearest = 1e18;
    for (const Track& t : rounded.tracks) {
        for (Point p : trackPoints(t)) nearest = std::min(nearest, std::hypot(static_cast<double>(p.x - fromMm(20)), static_cast<double>(p.y - fromMm(5))));
    }
    CHECK(std::abs(nearest - static_cast<double>(fromMm(2)) * (std::sqrt(2.0) - 1)) < static_cast<double>(fromMm(0.02)));
    // Each corner is one track that is an arc: the L's turns 90 degrees round a centre 2 mm from both tracks.
    CHECK(std::count_if(rounded.tracks.begin(), rounded.tracks.end(), [](const Track& t) { return t.net == 1; }) == 2 + 1 + 2 + 1);
    const auto bent = std::find_if(rounded.tracks.begin(), rounded.tracks.end(), [](const Track& t) { return t.bow != 0 && t.a.y < fromMm(10); });
    REQUIRE(bent != rounded.tracks.end());
    TrackArc arc;
    REQUIRE(trackArc(*bent, arc));
    CHECK(std::abs(arc.radius - 2e6) < 10);
    CHECK(std::abs(arc.centreX - 18e6) < 10);
    CHECK(std::abs(arc.centreY - 7e6) < 10);
    CHECK(std::abs(std::abs(arc.sweep) - 3.14159265358979323846 / 2) < 1e-5);
    CHECK(std::abs(trackLength(*bent) - 3.14159265358979323846 * 1e6) < 10);   // a quarter of a circle of 2 mm
    // The net is as long as its straight pieces and the arcs, measured along them.
    double sum = 0;
    for (const Track& t : rounded.tracks) {
        if (t.net == 1) sum += trackLength(t);
    }
    CHECK(std::abs(netLength(rounded, 1) - sum) < 1);
    // Rounding again changes nothing: the arcs have no corners of their own.
    Board twice = rounded;
    std::vector<std::size_t> everything(twice.tracks.size());
    std::iota(everything.begin(), everything.end(), 0);
    CHECK(route::roundCorners(twice, everything, fromMm(2)) == 0);
    // The net still joins its ends; the tracks of B are as they were; nothing breaks the rules.
    CHECK(touches({fromMm(5), fromMm(5)}));
    CHECK(touches({fromMm(20), fromMm(20)}));
    CHECK(std::count_if(rounded.tracks.begin(), rounded.tracks.end(), [&](const Track& t) { return t.net == b; }) == 1);
    for (const drc::Violation& violation : drc::check(rounded).violations) {
        CHECK(violation.type != "clearance");
        CHECK(violation.type != "short");
    }

    // A via in the inside of the corner, where the arc would pass: that corner stays.
    Board blocked = board;
    blocked.vias.push_back({b, {fromMm(19.2), fromMm(5.8)}, fromMm(0.6), fromMm(0.3)});
    CHECK(route::roundCorners(blocked, all, fromMm(2)) == 1);   // only the Z
    CHECK(std::any_of(blocked.tracks.begin(), blocked.tracks.end(), [](const Track& t) { return t.b == Point{fromMm(20), fromMm(5)}; }));
    // A via at the corner itself, or a radius of 0: nothing.
    Board onVia = board;
    onVia.vias.push_back({a, {fromMm(20), fromMm(5)}, fromMm(0.6), fromMm(0.3)});
    CHECK(route::roundCorners(onVia, all, fromMm(2)) == 1);
    Board none = board;
    CHECK(route::roundCorners(none, all, 0) == 0);
    // A short track gets a smaller radius: the arc takes half of it at most.
    Board shortOne = board;
    CHECK(route::roundCorners(shortOne, all, fromMm(50)) == 2);
    for (const drc::Violation& violation : drc::check(shortOne).violations) CHECK(violation.type != "clearance");
}

TEST_CASE("A meander is folded on the side and around the place asked for") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(20));
    board.nets = {{""}, {"CLK"}};
    board.tracks.push_back({1, 0, {fromMm(5), fromMm(10)}, {fromMm(55), fromMm(10)}, fromMm(0.2)});
    const auto spread = [&](Coord& left, Coord& right, Coord& low, Coord& high) {
        left = fromMm(60), right = 0, low = fromMm(20), high = 0;
        for (const Track& t : board.tracks) {
            for (const Point p : {t.a, t.b}) {
                if (p.y == fromMm(10)) continue;   // on the line of the track
                left = std::min(left, p.x), right = std::max(right, p.x), low = std::min(low, p.y), high = std::max(high, p.y);
            }
        }
    };
    const std::vector<Track> straight = board.tracks;
    // To the right of the track (below it, seen from its first end going +x), near its first end.
    route::TuneResult result = route::tuneLengthAt(board, 0, fromMm(54), fromMm(1), 0, route::Corners::Cut, -1, 8e6);
    REQUIRE(result.done);
    CHECK(std::abs(netLength(board, 1) - 54e6) < 2000);
    Coord left, right, low, high;
    spread(left, right, low, high);
    CHECK(high <= fromMm(10));
    CHECK(low >= fromMm(9) - 1);
    CHECK(left >= fromMm(5));           // kept on the track although asked near its end
    CHECK(right < fromMm(30));          // and near that end, not in the middle
    // To the left, around 40 mm along.
    board.tracks = straight;
    result = route::tuneLengthAt(board, 0, fromMm(54), fromMm(1), 0, route::Corners::Cut, 1, 40e6);
    REQUIRE(result.done);
    spread(left, right, low, high);
    CHECK(low >= fromMm(10));
    CHECK(left > fromMm(30));
    CHECK(right < fromMm(55));
    // The plain call is the middle, whichever side.
    board.tracks = straight;
    REQUIRE(route::tuneLength(board, 0, fromMm(54), fromMm(1)).done);
    spread(left, right, low, high);
    CHECK(std::abs((left + right) / 2 - fromMm(30)) < fromMm(1));
}

TEST_CASE("Two dense ball grids with uneven balls are joined within the rules, by blind and buried vias too") {
    for (const bool spans : {false, true}) {
        std::mt19937 random(7);
        Board board;
        board.setRectangularOutline(fromMm(60), fromMm(30));
        board.copperLayers = 6;
        board.rules.clearance = fromMm(0.1);
        board.rules.trackWidth = board.rules.minTrackWidth = fromMm(0.1);
        board.rules.viaDiameter = board.rules.minViaDiameter = fromMm(0.4);
        board.rules.viaDrill = fromMm(0.2);
        board.rules.holeToHole = fromMm(0.2);
        board.rules.edgeClearance = fromMm(0.45);
        board.rules.holeClearance = fromMm(0.35);
        if (spans) board.rules.viaSpans = {{0, 1}, {1, 4}, {4, 5}};
        // Eight by eight at 0.8 mm, some balls missing, each of a size of its own and a little out of its place.
        std::vector<int> nets;
        for (int n = 0; n < 40; ++n) nets.push_back(board.addNet("D" + std::to_string(n)));
        for (int side = 0; side < 2; ++side) {
            Footprint grid;
            grid.reference = "U" + std::to_string(side + 1);
            grid.position = {fromMm(side ? 45 : 15), fromMm(15)};
            std::size_t next = 0;
            for (int row = 0; row < 8; ++row) {
                for (int column = 0; column < 8; ++column) {
                    if ((row * 5 + column * 3) % 7 == 0) continue;
                    Pad ball;
                    ball.name = std::string(1, static_cast<char>('A' + row)) + std::to_string(column + 1);
                    ball.shape = PadShape::Circle;
                    ball.width = ball.height = fromMm(0.3 + 0.01 * static_cast<double>(random() % 12));
                    ball.offset = {fromMm(-2.8 + column * 0.8 + 0.001 * static_cast<double>(random() % 40)), fromMm(-2.8 + row * 0.8 + 0.001 * static_cast<double>(random() % 40))};
                    if (next < nets.size()) ball.net = nets[side ? nets.size() - 1 - next : next];
                    ++next;
                    grid.pads.push_back(ball);
                }
            }
            board.footprints.push_back(grid);
        }
        Footprint hole = padAt("H1", 30, 15, 3, 3, 0);
        hole.pads[0].type = PadType::Mechanical;
        hole.pads[0].drill = fromMm(3);
        board.footprints.push_back(hole);
        REQUIRE(copperFaults(board) == 0);
        const route::Result result = route::autoroute(board);
        INFO("spans " << spans << " routed " << result.routed << " failed " << result.failed);
        CHECK(copperFaults(board) == 0);
        CHECK(result.routed >= 36);
        if (spans) CHECK(std::any_of(board.vias.begin(), board.vias.end(), [&](const Via& via) { return !viaIsThrough(board, via); }));
    }
}

TEST_CASE("The search that keeps every direction lays within the rules too, and not worse") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    for (int n = 0; n < 12; ++n) {
        const int net = board.addNet("N" + std::to_string(n));
        board.footprints.push_back(padAt("A" + std::to_string(n), 3 + (n % 4) * 1.5, 4 + (n / 4) * 8, 0.8, 0.8, net));
        board.footprints.push_back(padAt("B" + std::to_string(n), 30 + (n * 7 % 4) * 1.5, 4 + (n * 5 % 3) * 8, 0.8, 0.8, net));
    }
    double corners[2] = {0, 0};
    for (const bool directions : {false, true}) {
        Board routed = board;
        route::Options options;
        options.directions = directions;
        CHECK(route::autoroute(routed, options).failed == 0);
        CHECK(copperFaults(routed) == 0);
        corners[directions] = static_cast<double>(routed.tracks.size());
    }
    CHECK(corners[1] <= corners[0] * 1.2);
}

TEST_CASE("A track drawn by hand goes as far towards the mouse as there is a way") {
    // A pad inside a closed ring of another net: the mouse is outside, where no way leads.
    Board board;
    board.outline = {{0, 0}, {fromMm(30), 0}, {fromMm(30), fromMm(30)}, {0, fromMm(30)}};
    board.nets = {{""}, {"IN"}, {"RING"}};
    const Coord low = fromMm(10), high = fromMm(20), width = fromMm(0.25);
    for (const auto& [a, b] : {std::pair{Point{low, low}, Point{high, low}}, std::pair{Point{high, low}, Point{high, high}}, std::pair{Point{high, high}, Point{low, high}},
                               std::pair{Point{low, high}, Point{low, low}}}) {
        board.tracks.push_back({2, 0, a, b, width});
    }
    const Point from{fromMm(15), fromMm(15)}, mouse{fromMm(26), fromMm(16)};
    route::HandOptions options;
    options.walk = true;
    options.width = width;
    const route::HandWay way = route::handWay(board, 1, 0, from, mouse, options);
    REQUIRE(way.clear);
    REQUIRE(way.points.size() >= 2);
    CHECK(way.points.front() == from);
    // Up to the ring, as near as the clearance lets it, and level with the mouse.
    CHECK(toMm(way.points.back().x) > 19.3);
    CHECK(toMm(way.points.back().x) < 20);
    CHECK(std::abs(toMm(way.points.back().y) - 16) < 0.1);
    for (std::size_t i = 1; i < way.points.size(); ++i) CHECK(route::trackIsClear(board, 1, 0, way.points[i - 1], way.points[i], width));
    // To a pad nothing but the pad will do.
    options.landing = true;
    CHECK_FALSE(route::handWay(board, 1, 0, from, mouse, options).clear);
}

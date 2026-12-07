#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/drc/Drc.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/Fabrication.h"
#include "ctrlboard/route/Router.h"
#include "helpers.h"

using namespace ctrlboard::core;
using namespace ctrlboard;

namespace {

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

int count(const drc::Report& report, const std::string& type) {
    return static_cast<int>(std::count_if(report.violations.begin(), report.violations.end(),
                                          [&](const drc::Violation& v) { return v.type == type; }));
}

// A 20 x 20 mm board with a ground pad in the lower half and a pour of GND on the front.
Board poured() {
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(20));
    board.footprints = {test::testPoint("G1", 5, 5)};
    test::connect(board, "GND", "G1", "1");
    Zone zone;
    zone.net = board.findNet("GND");
    zone.layer = 0;
    board.zones.push_back(zone);
    return board;
}

bool anyStrokeAbove(const Board& board, double y) {
    return std::any_of(board.zones[0].fill.begin(), board.zones[0].fill.end(),
                       [&](const auto& stroke) { return stroke.first.y > fromMm(y); });
}

}  // namespace

TEST_CASE("Poured copper fills the board and keeps away from the edge and from other nets") {
    Board board = poured();
    board.footprints.push_back(test::testPoint("S1", 12, 12));
    test::connect(board, "SIG", "S1", "1");
    board.tracks.push_back({board.findNet("SIG"), 0, {fromMm(12), fromMm(12)}, {fromMm(16), fromMm(16)}, fromMm(0.25)});
    fillZones(board);

    REQUIRE(board.zones[0].fill.size() > 100);
    // The pour reaches the far corner.
    REQUIRE(anyStrokeAbove(board, 19));
    // Clearance to the SIG pad and track, the board edge: all kept.
    requireClean(board);

    // The same pour on the other layer has nothing to hold on to: the ground
    // pad is surface-mount on the front, so nothing is poured.
    board.zones[0].layer = 1;
    fillZones(board);
    REQUIRE(board.zones[0].fill.empty());
}

TEST_CASE("A piece of the pour that reaches no copper of its net is left out") {
    Board board = poured();
    // A track of another net from edge to edge cuts the board in two.
    const int signal = board.addNet("SIG");
    board.tracks.push_back({signal, 0, {fromMm(0.5), fromMm(10)}, {fromMm(19.5), fromMm(10)}, fromMm(0.25)});
    fillZones(board);
    REQUIRE_FALSE(board.zones[0].fill.empty());
    REQUIRE_FALSE(anyStrokeAbove(board, 10));

    // With the loose pieces kept, the upper half is there too.
    fillZones(board, true);
    REQUIRE(anyStrokeAbove(board, 10));

    // A ground via in the upper half holds that piece.
    board.vias.push_back({board.findNet("GND"), {fromMm(10), fromMm(15)}, fromMm(0.6), fromMm(0.3)});
    fillZones(board);
    REQUIRE(anyStrokeAbove(board, 10));
    REQUIRE(count(drc::check(board), "clearance") == 0);
}

TEST_CASE("A zone with its own outline stays inside it") {
    Board board = poured();
    board.zones[0].outline = {{fromMm(2), fromMm(2)}, {fromMm(9), fromMm(2)}, {fromMm(9), fromMm(8)}, {fromMm(2), fromMm(8)}};
    fillZones(board);
    REQUIRE_FALSE(board.zones[0].fill.empty());
    for (const auto& [from, to] : board.zones[0].fill) {
        REQUIRE(from.x >= fromMm(2));
        REQUIRE(to.x <= fromMm(9));
        REQUIRE(from.y >= fromMm(2));
        REQUIRE(from.y <= fromMm(8));
    }
}

TEST_CASE("Copper keeps away from mounting holes") {
    Board board = poured();
    Footprint hole;
    hole.reference = "H1";
    Pad pad;
    pad.type = PadType::Mechanical;
    pad.shape = PadShape::Circle;
    pad.width = pad.height = pad.drill = fromMm(3.2);
    hole.pads.push_back(pad);
    hole.position = {fromMm(12), fromMm(5)};
    board.footprints.push_back(hole);
    fillZones(board);
    requireClean(board);

    // A track drawn by hand across the hole is reported.
    board.zones.clear();
    board.tracks.push_back({board.findNet("GND"), 0, {fromMm(5), fromMm(5)}, {fromMm(18), fromMm(5)}, fromMm(0.25)});
    REQUIRE(count(drc::check(board), "hole_clearance") == 1);

    // The router goes around it.
    board.tracks.clear();
    board.footprints.push_back(test::testPoint("G2", 18, 5));
    test::connect(board, "GND", "G2", "1");
    const route::Result result = route::autoroute(board);
    REQUIRE(result.failed == 0);
    requireClean(board);
}

TEST_CASE("The router joins pads to the pour with vias and keeps signals off its layer") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 5, 5), test::chip("R2", 25, 5), test::chip("R3", 5, 15), test::chip("R4", 25, 15)};
    for (const char* reference : {"R1", "R2", "R3", "R4"}) {
        test::connect(board, "GND", reference, "1");
    }
    test::connect(board, "A", "R1", "2");
    test::connect(board, "A", "R4", "2");
    test::connect(board, "B", "R2", "2");
    test::connect(board, "B", "R3", "2");
    Zone zone;
    zone.net = board.findNet("GND");
    zone.layer = 1;
    board.zones.push_back(zone);

    const route::Result result = route::autoroute(board);
    REQUIRE(result.failed == 0);
    REQUIRE(findAirwires(board).empty());
    requireClean(board);

    // Every ground pad went down to the pour through its own via nearby,
    // instead of a long track from pad to pad.
    const int ground = board.findNet("GND");
    const auto groundVias = std::count_if(board.vias.begin(), board.vias.end(), [&](const Via& via) { return via.net == ground; });
    REQUIRE(groundVias == 4);
    for (const route::NetResult& net : result.nets) {
        if (net.net == ground) {
            REQUIRE(net.lengthMm < 8);
        }
    }
    REQUIRE_FALSE(board.zones[0].fill.empty());

    // The two signals cross. With the back given to the pour they still make
    // it, and the pour stays in one piece around whatever they needed there.
    const Connectivity connectivity = findConnectivity(board);
    int piece = -1;
    for (std::size_t i = 0; i < connectivity.items.size(); ++i) {
        if (connectivity.items[i].kind == CopperItem::Kind::Zone) {
            REQUIRE((piece < 0 || piece == connectivity.group[i]));
            piece = connectivity.group[i];
        }
    }

    // Running it again changes nothing.
    const std::size_t tracks = board.tracks.size();
    const std::size_t vias = board.vias.size();
    REQUIRE(route::autoroute(board).failed == 0);
    REQUIRE(board.tracks.size() == tracks);
    REQUIRE(board.vias.size() == vias);
}

TEST_CASE("Zones are saved with the board and poured again when it is read") {
    Board board = poured();
    board.zones[0].minWidth = fromMm(0.3);
    board.zones[0].outline = {{fromMm(1), fromMm(1)}, {fromMm(15), fromMm(1)}, {fromMm(1), fromMm(9)}};
    fillZones(board);
    const std::size_t strokes = board.zones[0].fill.size();
    REQUIRE(strokes > 0);

    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.zones.size() == 1);
    REQUIRE(loaded.zones[0].minWidth == fromMm(0.3));
    REQUIRE(loaded.zones[0].outline.size() == 3);
    REQUIRE(loaded.zones[0].fill.size() == strokes);

    // The pour is in the Gerber file of its layer and not in the other.
    const auto files = io::fabricationFiles(loaded, "z");
    REQUIRE(files.at("z-F_Cu.gbr").find("C,0.300000*%") != std::string::npos);
    REQUIRE(files.at("z-B_Cu.gbr").find("C,0.300000*%") == std::string::npos);
}

TEST_CASE("Routing a finished board once more makes it shorter, never worse") {
    // Six nets across each other on two layers.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(30));
    for (int i = 0; i < 6; ++i) {
        const std::string n = std::to_string(i);
        board.footprints.push_back(test::testPoint("L" + n, 3, 6 + 3.5 * i));
        board.footprints.push_back(test::testPoint("R" + n, 27, 6 + 3.5 * ((i * 5 + 2) % 6)));
        test::connect(board, "N" + n, "L" + n, "1");
        test::connect(board, "N" + n, "R" + n, "1");
    }
    Board plain = board;
    route::Options once;
    once.optimizePasses = 0;
    const route::Result before = route::autoroute(plain, once);
    const route::Result after = route::autoroute(board);
    REQUIRE(before.failed == 0);
    REQUIRE(after.failed == 0);

    const auto cost = [](const route::Result& result) {
        double total = 0;
        for (const route::NetResult& net : result.nets) {
            total += net.lengthMm + 3.0 * net.vias;
        }
        return total;
    };
    REQUIRE(cost(after) <= cost(before) + 1e-6);
    requireClean(board);
}

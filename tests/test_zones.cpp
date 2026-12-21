#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <string>

#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Teardrops.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/drc/Drc.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/Fabrication.h"
#include "ctrlboard/io/Ipc2581.h"
#include "ctrlboard/io/Odb.h"
#include "ctrlboard/io/View3d.h"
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

TEST_CASE("The edge of poured copper follows what it goes around: a smooth outline, not steps of its rows") {
    Board board = poured();
    board.footprints.push_back(test::testPoint("S1", 12.03, 12.07));
    test::connect(board, "SIG", "S1", "1");
    fillZones(board);
    // Around the round pad of the other net the copper runs along a circle: strokes that slant.
    const Vec2 pad{static_cast<double>(fromMm(12.03)), static_cast<double>(fromMm(12.07))};
    int around = 0;
    for (const auto& [from, to] : board.zones[0].fill) {
        const bool slanted = from.x != to.x && from.y != to.y;
        const double near = std::hypot(static_cast<double>(from.x) - pad.x, static_cast<double>(from.y) - pad.y);
        around += slanted && near < fromMm(2);
    }
    REQUIRE(around > 8);
    requireClean(board);  // and they keep the clearance all the same
}

TEST_CASE("Poured copper keeps the wider clearance of an area with its own rules") {
    Board board = poured();
    board.footprints.push_back(test::testPoint("S1", 12, 12));
    test::connect(board, "SIG", "S1", "1");
    const Shape pad = padShape(board.footprints.back(), board.footprints.back().pads[0]);
    const auto nearest = [&] {
        double least = 1e300;
        for (const auto& [from, to] : board.zones[0].fill) {
            least = std::min(least, distance(Shape::capsule(toVec(from), toVec(to), static_cast<double>(board.zones[0].minWidth) / 2), pad));
        }
        return least;
    };
    fillZones(board);
    const double plain = nearest();
    REQUIRE(plain >= static_cast<double>(board.rules.clearance) - 1000);
    REQUIRE(plain < static_cast<double>(fromMm(0.8)));

    RuleArea area;
    area.name = "mains";
    area.clearance = fromMm(1.0);
    area.outline = {{fromMm(9), fromMm(9)}, {fromMm(15), fromMm(9)}, {fromMm(15), fromMm(15)}, {fromMm(9), fromMm(15)}};
    board.ruleAreas = {area};
    fillZones(board);
    REQUIRE(nearest() >= static_cast<double>(fromMm(1.0)) - 1000);
    requireClean(board);

    // An area with a tighter clearance that holds the pad and the room around it: the pour comes nearer
    // than the rules of the board allow elsewhere, and the rule check agrees.
    board.rules.clearance = fromMm(0.4);
    board.ruleAreas[0].name = "fine pitch";
    board.ruleAreas[0].clearance = fromMm(0.15);
    fillZones(board);
    REQUIRE(nearest() >= static_cast<double>(fromMm(0.15)) - 1000);
    REQUIRE(nearest() < static_cast<double>(fromMm(0.4)));
    requireClean(board);
    // The same area too small to hold the room around the pad is not used: the usual clearance stays.
    board.ruleAreas[0].outline = {{fromMm(11.5), fromMm(11.5)}, {fromMm(12.5), fromMm(11.5)}, {fromMm(12.5), fromMm(12.5)}, {fromMm(11.5), fromMm(12.5)}};
    fillZones(board);
    REQUIRE(nearest() >= static_cast<double>(fromMm(0.4)) - 1000);
}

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

TEST_CASE("Copper drawn as it is fills its whole outline and keeps no clearance") {
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(20));
    const int other = board.addNet("SIG");
    Track track;
    track.net = other;
    track.layer = 0;
    track.width = fromMm(0.3);
    track.a = {fromMm(0), fromMm(5)};
    track.b = {fromMm(20), fromMm(5)};
    board.tracks.push_back(track);
    Zone shape;
    shape.layer = 0;
    shape.minWidth = fromMm(0.1);
    shape.keepIslands = true;
    shape.outline = {{fromMm(2), fromMm(2)}, {fromMm(8), fromMm(2)}, {fromMm(8), fromMm(8)}, {fromMm(2), fromMm(8)}};
    board.zones.push_back(shape);
    const auto rowsAt = [&](Coord y) {
        int found = 0;
        for (const auto& [from, to] : board.zones[0].fill) {
            if (std::abs(from.y - y) <= fromMm(0.05) && from.x <= fromMm(2.06) && to.x >= fromMm(7.94)) ++found;
        }
        return found;
    };
    // As a pour it keeps away from the track of the other net.
    fillZones(board);
    REQUIRE(rowsAt(fromMm(5)) == 0);
    // Drawn as it is, the row across the track is whole, and nothing reaches past the outline.
    board.zones[0].solid = true;
    fillZones(board);
    REQUIRE(rowsAt(fromMm(5)) > 0);
    for (const auto& [from, to] : board.zones[0].fill) {
        REQUIRE(from.x >= fromMm(2) - 1);
        REQUIRE(to.x <= fromMm(8) + 1);
        REQUIRE(from.y >= fromMm(2) - 1);
        REQUIRE(from.y <= fromMm(8) + 1);
    }
    // The rule check reports where it touches the other net.
    const drc::Report report = drc::check(board);
    REQUIRE(report.violations.size() > 0);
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

    // The pour is in the Gerber file of its layer, as filled regions, and not in the other.
    const auto files = io::fabricationFiles(loaded, "z");
    REQUIRE(files.at("z-F_Cu.gbr").find("G36*") != std::string::npos);
    REQUIRE(files.at("z-B_Cu.gbr").find("G36*") == std::string::npos);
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

namespace {

// Is the point under poured copper of the first zone?
bool poursOver(const Board& board, double x, double y) {
    const double radius = static_cast<double>(board.zones[0].minWidth) / 2;
    return std::any_of(board.zones[0].fill.begin(), board.zones[0].fill.end(), [&](const auto& stroke) {
        return distance(Vec2{static_cast<double>(fromMm(x)), static_cast<double>(fromMm(y))},
                        Shape::capsule(toVec(stroke.first), toVec(stroke.second), radius)) <= 0;
    });
}

}  // namespace

TEST_CASE("A pour with thermal relief reaches a pad of its net by four spokes only") {
    Board board = poured();
    board.footprints[0] = test::testPoint("G1", 5, 5, 2.0);
    test::connect(board, "GND", "G1", "1");
    board.zones[0].padConnection = Zone::PadConnection::Thermal;
    board.zones[0].thermalGap = fromMm(0.4);
    board.zones[0].spokeWidth = fromMm(0.4);
    fillZones(board);

    REQUIRE(board.zones[0].fill.size() > 100);
    REQUIRE(poursOver(board, 6.2, 5.0));          // on a spoke, in the gap
    REQUIRE(poursOver(board, 5.0, 3.8));
    REQUIRE_FALSE(poursOver(board, 6.2, 6.2));    // between two spokes the gap is free of copper
    REQUIRE_FALSE(poursOver(board, 3.8, 6.2));
    REQUIRE(poursOver(board, 7.0, 7.0));          // beyond the gap the pour is solid
    requireClean(board);

    // Told to keep away from pads, the pour has nothing to hold on to here.
    board.zones[0].padConnection = Zone::PadConnection::None;
    fillZones(board);
    REQUIRE(board.zones[0].fill.empty());

    // The setting is kept in the file.
    board.zones[0].padConnection = Zone::PadConnection::Thermal;
    const Board again = io::readBoard(io::writeBoard(board));
    REQUIRE(again.zones[0].padConnection == Zone::PadConnection::Thermal);
    REQUIRE(again.zones[0].thermalGap == fromMm(0.4));
}

TEST_CASE("A keepout area stays free of poured copper and tracks in it are reported") {
    Board board = poured();
    Keepout keepout;
    keepout.outline = {{fromMm(10), fromMm(10)}, {fromMm(15), fromMm(10)}, {fromMm(15), fromMm(15)}, {fromMm(10), fromMm(15)}};
    board.keepouts.push_back(keepout);
    fillZones(board);

    REQUIRE(poursOver(board, 17, 17));
    REQUIRE_FALSE(poursOver(board, 12.5, 12.5));
    REQUIRE_FALSE(poursOver(board, 10.05, 12.5));
    requireClean(board);

    board.tracks.push_back({board.findNet("GND"), 0, {fromMm(5), fromMm(5)}, {fromMm(12), fromMm(12)}, fromMm(0.25)});
    board.vias.push_back({board.findNet("GND"), {fromMm(14), fromMm(14)}, fromMm(0.6), fromMm(0.3)});
    REQUIRE(count(drc::check(board), "keepout") == 2);
    // On another layer only, the track on the front is allowed; the via still is not.
    board.keepouts[0].layer = 1;
    REQUIRE(count(drc::check(board), "keepout") == 1);

    const Board again = io::readBoard(io::writeBoard(board));
    REQUIRE(again.keepouts == board.keepouts);
}

TEST_CASE("Teardrops widen a track where it ends in a via and come out again") {
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(20));
    const int net = board.addNet("SIG");
    board.vias.push_back({net, {fromMm(10), fromMm(10)}, fromMm(0.8), fromMm(0.4)});
    board.tracks.push_back({net, 0, {fromMm(10), fromMm(10)}, {fromMm(15), fromMm(10)}, fromMm(0.2)});

    REQUIRE(addTeardrops(board) == 1);
    REQUIRE(board.tracks.size() > 3);
    Coord widest = 0;
    for (std::size_t t = 1; t < board.tracks.size(); ++t) {
        REQUIRE(board.tracks[t].teardrop);
        REQUIRE(board.tracks[t].a == Point{fromMm(10.8), fromMm(10)});   // one via width back along the track
        widest = std::max(widest, std::abs(board.tracks[t].b.y - fromMm(10)));
    }
    REQUIRE(widest == fromMm(0.3));   // the strands stay inside the via
    REQUIRE(count(drc::check(board), "dangling_track") == 1);   // only the far end of the track itself

    // Laying them again does not pile them up.
    const std::size_t tracks = board.tracks.size();
    REQUIRE(addTeardrops(board) == 1);
    REQUIRE(board.tracks.size() == tracks);

    // Copper of another net close by: the teardrop is left out there.
    board.footprints.push_back(test::testPoint("X1", 10.4, 10.6, 0.3));
    test::connect(board, "OTHER", "X1", "1");
    REQUIRE(addTeardrops(board) == 0);

    REQUIRE(removeTeardrops(board) == 0);
    REQUIRE(board.tracks.size() == 1);
    REQUIRE_FALSE(io::readBoard(io::writeBoard(board)).tracks[0].teardrop);
}

namespace {
double areaOf(const std::vector<Point>& ring) {
    double sum = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const Point a = ring[i], b = ring[(i + 1) % ring.size()];
        sum += static_cast<double>(a.x) * static_cast<double>(b.y) - static_cast<double>(b.x) * static_cast<double>(a.y);
    }
    return std::abs(sum) / 2;
}
}  // namespace

TEST_CASE("Poured copper goes to the factory as filled areas with holes, or as pieces without holes for Gerber") {
    Board board = poured();
    for (int i = 0; i < 4; ++i) {
        board.footprints.push_back(test::testPoint("S" + std::to_string(i + 1), 4 + 4 * i, 14 + 0.3 * i));
        test::connect(board, "SIG" + std::to_string(i), "S" + std::to_string(i + 1), "1");
    }
    fillZones(board);
    const std::vector<ZoneArea> areas = zoneAreas(board.zones[0]);
    REQUIRE(areas.size() == 1);
    REQUIRE(areas[0].holes.size() == 4);  // a hole around every pad of another net
    double copper = areaOf(areas[0].outline);
    for (const auto& hole : areas[0].holes) copper -= areaOf(hole);

    // Without holes the pieces cover the same copper, no more and no less.
    const std::vector<std::vector<Point>> surfaces = zoneSurfaces(board.zones[0]);
    REQUIRE(surfaces.size() > 1);
    double pieces = 0;
    for (const auto& surface : surfaces) pieces += areaOf(surface);
    REQUIRE(std::abs(pieces - copper) < copper * 1e-9);

    // Gerber: regions, not thousands of strokes.
    const auto files = io::fabricationFiles(board, "t");
    const std::string& front = files.at("t-F_Cu.gbr");
    std::size_t regions = 0;
    for (std::size_t at = front.find("G36*"); at != std::string::npos; at = front.find("G36*", at + 1)) ++regions;
    REQUIRE(regions == surfaces.size());
    REQUIRE(front.size() < 60'000);

    // ODB++: one surface, its holes in it; IPC-2581: one contour with four cutouts.
    std::string odb;
    for (const auto& [path, text] : io::odbFiles(board, "t")) {
        if (path.find("/layers/top/features") != std::string::npos || path.find("layers/l1") != std::string::npos) odb += text;
    }
    std::size_t holes = 0;
    for (std::size_t at = odb.find(" H\n"); at != std::string::npos; at = odb.find(" H\n", at + 1)) ++holes;
    REQUIRE(holes == 4);
    const std::string xml = io::ipc2581(board, "t");
    std::size_t cutouts = 0;
    for (std::size_t at = xml.find("<Cutout>"); at != std::string::npos; at = xml.find("<Cutout>", at + 1)) ++cutouts;
    REQUIRE(cutouts == 4);

    // A zone whose outlines are not known (copper read from another program) still goes out as its strokes.
    board.zones[0].filled.clear();
    REQUIRE(zoneSurfaces(board.zones[0]).empty());
    const std::string strokes = io::fabricationFiles(board, "t").at("t-F_Cu.gbr");
    REQUIRE(strokes.find("G36*") == std::string::npos);
}

TEST_CASE("In 3D poured copper is its surface: the area of its triangles is the area of the copper") {
    Board board = poured();
    board.footprints.push_back(test::testPoint("S1", 8, 14));
    test::connect(board, "SIG", "S1", "1");
    fillZones(board);
    double copper = 0;
    for (const ZoneArea& area : zoneAreas(board.zones[0])) {
        copper += areaOf(area.outline);
        for (const auto& hole : area.holes) copper -= areaOf(hole);
    }
    const auto pourArea = [](const io::Scene& scene) {
        // The pour lies a hair above the board, lower than pads and tracks.
        double sum = 0;
        for (const io::Triangle& t : scene.triangles) {
            if (t.id != 0 || std::abs(t.a.z - t.b.z) > 1e-9 || std::abs(t.a.z - t.c.z) > 1e-9) continue;
            if (std::abs(t.a.z - (1.6 + 0.006)) > 1e-6) continue;
            sum += std::abs((t.b.x - t.a.x) * (t.c.y - t.a.y) - (t.c.x - t.a.x) * (t.b.y - t.a.y)) / 2;
        }
        return sum;
    };
    const io::Scene surface = io::buildScene(board);
    const double mm2 = copper / 1e12;
    REQUIRE(pourArea(surface) == Catch::Approx(mm2).epsilon(1e-6));
    // A pour without known outlines is drawn by its strokes, which lie over each other: far more triangles.
    board.zones[0].filled.clear();
    const io::Scene strokes = io::buildScene(board);
    REQUIRE(strokes.triangles.size() > surface.triangles.size());
}

TEST_CASE("A pour keeps its own clearance, overlapping pours go by priority, and a hatched pour has openings") {
    // Own clearance: wider than the rules, around a pad of another net.
    Board board = poured();
    board.footprints.push_back(test::testPoint("S1", 12, 12));
    test::connect(board, "SIG", "S1", "1");
    fillZones(board);
    const auto nearest = [](const Board& b, Point at) {
        double gap = 1e18;
        for (const ZoneArea& area : zoneAreas(b.zones[0])) {
            for (std::size_t i = 0; i < area.outline.size(); ++i) {
                gap = std::min(gap, pointSegmentDistance(toVec(at), toVec(area.outline[i]), toVec(area.outline[(i + 1) % area.outline.size()])));
            }
            for (const auto& hole : area.holes) {
                for (std::size_t i = 0; i < hole.size(); ++i) gap = std::min(gap, pointSegmentDistance(toVec(at), toVec(hole[i]), toVec(hole[(i + 1) % hole.size()])));
            }
        }
        return gap;
    };
    const Point pad = padPosition(board.footprints[1], board.footprints[1].pads[0]);
    const double usual = nearest(board, pad);
    board.zones[0].clearance = board.rules.clearance + fromMm(1);
    fillZones(board);
    CHECK(nearest(board, pad) > usual + 0.9e6);
    requireClean(board);
    // Never less than the rules: a smaller one leaves the rules' clearance.
    board.zones[0].clearance = fromMm(0.01);
    fillZones(board);
    CHECK(std::abs(nearest(board, pad) - usual) < 0.02e6);

    // Two overlapping pours of different nets on one layer: the one with the higher priority keeps the overlap.
    Board both = poured();
    both.footprints.push_back(test::testPoint("P1", 15, 15));
    test::connect(both, "VCC", "P1", "1");
    Zone power;
    power.net = both.findNet("VCC");
    power.layer = 0;
    power.outline = {{fromMm(8), fromMm(8)}, {fromMm(19), fromMm(8)}, {fromMm(19), fromMm(19)}, {fromMm(8), fromMm(19)}};
    both.zones.push_back(power);
    const auto covers = [](const Zone& zone, Point at) {
        for (const ZoneArea& area : zoneAreas(zone)) {
            if (insidePolygon(toVec(at), area.outline)) {
                bool inHole = false;
                for (const auto& hole : area.holes) inHole = inHole || insidePolygon(toVec(at), hole);
                if (!inHole) return true;
            }
        }
        return false;
    };
    const Point overlap{fromMm(12), fromMm(12)};
    fillZones(both);
    CHECK(covers(both.zones[0], overlap));    // GND, first in the list
    CHECK(!covers(both.zones[1], overlap));
    both.zones[1].priority = 1;
    fillZones(both);
    CHECK(covers(both.zones[1], overlap));    // VCC now first
    CHECK(!covers(both.zones[0], overlap));
    requireClean(both);

    // Hatched: openings of the gap's size inside, the border whole; still within the rules.
    Board grid = poured();
    grid.zones[0].hatched = true;
    grid.zones[0].hatchWidth = fromMm(0.5);
    grid.zones[0].hatchGap = fromMm(1.0);
    fillZones(grid);
    const std::vector<ZoneArea> areas = zoneAreas(grid.zones[0]);
    REQUIRE(!areas.empty());
    std::size_t holes = 0;
    for (const ZoneArea& area : areas) holes += area.holes.size();
    CHECK(holes > 50);
    const Coord inEdge = grid.rules.edgeClearance + fromMm(0.25);   // inside the solid border along the edge
    for (double y = 2; y < 18; y += 0.37) CHECK(covers(grid.zones[0], {inEdge, fromMm(y)}));
    requireClean(grid);
    // Kept in the file with its other settings.
    grid.zones[0].name = "GND front";
    grid.zones[0].priority = 3;
    grid.zones[0].clearance = fromMm(0.4);
    const Board again = io::readBoard(io::writeBoard(grid));
    CHECK(again.zones[0].hatched);
    CHECK(again.zones[0].hatchWidth == fromMm(0.5));
    CHECK(again.zones[0].hatchGap == fromMm(1.0));
    CHECK(again.zones[0].name == "GND front");
    CHECK(again.zones[0].priority == 3);
    CHECK(again.zones[0].clearance == fromMm(0.4));

    // Turned 45 degrees: the sides of the openings run diagonally; still within the rules, and kept in the file.
    grid.zones[0].hatchAngle = 45;
    fillZones(grid);
    std::size_t diagonal = 0, square = 0;
    for (const ZoneArea& area : zoneAreas(grid.zones[0])) {
        for (const auto& hole : area.holes) {
            for (std::size_t i = 0; i < hole.size(); ++i) {
                const Vec2 d{static_cast<double>(hole[(i + 1) % hole.size()].x - hole[i].x), static_cast<double>(hole[(i + 1) % hole.size()].y - hole[i].y)};
                if (std::hypot(d.x, d.y) < 2e5) continue;
                if (std::abs(std::abs(d.x) - std::abs(d.y)) < 0.05 * std::hypot(d.x, d.y)) ++diagonal;
                else if (std::abs(d.x) < 1e3 || std::abs(d.y) < 1e3) ++square;
            }
        }
    }
    CHECK(diagonal > 100);
    CHECK(diagonal > 4 * square);
    requireClean(grid);
    CHECK(io::readBoard(io::writeBoard(grid)).zones[0].hatchAngle == 45);

    // Its own clearance from the board edge, wider than the rules: the copper stays further in.
    Board kept = poured();
    const Coord rule = kept.rules.edgeClearance;
    kept.zones[0].edgeClearance = rule + fromMm(1);
    fillZones(kept);
    CHECK(!covers(kept.zones[0], {rule + fromMm(0.5), fromMm(10)}));
    CHECK(covers(kept.zones[0], {rule + fromMm(1.3), fromMm(10)}));
    CHECK(io::readBoard(io::writeBoard(kept)).zones[0].edgeClearance == rule + fromMm(1));
    // Narrower than the rules does not count: the rules always hold.
    kept.zones[0].edgeClearance = 1;
    fillZones(kept);
    CHECK(covers(kept.zones[0], {rule + fromMm(0.3), fromMm(10)}));
    CHECK(!covers(kept.zones[0], {rule / 2, fromMm(10)}));
}

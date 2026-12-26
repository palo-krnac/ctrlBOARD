// The shape of the board, connectors on its edge and screw holes.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "ctrleda/core/BasicLibrary.h"
#include "ctrleda/core/BoardShape.h"
#include "ctrleda/core/Geometry.h"
#include "ctrleda/core/Model3d.h"
#include "ctrleda/core/Zones.h"
#include "ctrleda/drc/Drc.h"
#include "ctrleda/io/BoardFile.h"
#include "ctrleda/io/ModelFile.h"
#include "ctrleda/io/Outputs.h"
#include "ctrleda/io/View3d.h"
#include "ctrleda/mcp/Server.h"
#include "ctrleda/mcp/Session.h"

using namespace ctrleda;
using namespace ctrleda::core;
using nlohmann::json;

namespace {

double areaOf(const std::vector<Point>& ring) {
    double twice = 0;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) twice += toMm(ring[j].x) * toMm(ring[i].y) - toMm(ring[i].x) * toMm(ring[j].y);
    return twice / 2;
}

bool crossesItself(const std::vector<Point>& ring) {
    const auto side = [](Point a, Point b, Point c) {
        const double value = toMm(b.x - a.x) * toMm(c.y - a.y) - toMm(b.y - a.y) * toMm(c.x - a.x);
        return value > 1e-9 ? 1 : value < -1e-9 ? -1 : 0;
    };
    const std::size_t n = ring.size();
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1) continue;
            const Point a = ring[i], b = ring[(i + 1) % n], c = ring[j], d = ring[(j + 1) % n];
            if (side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0) return true;
        }
    }
    return false;
}

json call(mcp::Server& server, const std::string& tool, const json& args, bool error = false) {
    const json request = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", tool}, {"arguments", args}}}};
    const json answer = json::parse(server.handleMessage(request.dump()));
    INFO(answer.dump());
    REQUIRE(answer.contains("result"));
    REQUIRE(answer["result"]["isError"].get<bool>() == error);
    return error ? answer["result"]["content"][0]["text"] : answer["result"]["structuredContent"];
}

}  // namespace

TEST_CASE("Outlines: rectangle, circle and rounded corners") {
    const std::vector<Point> plain = rectangleOutline({fromMm(50), fromMm(30)}, {0, 0});
    REQUIRE(plain.size() == 4);
    REQUIRE(areaOf(plain) == 1500);
    REQUIRE(outlineSize(plain).rectangle);
    REQUIRE(rectangleOutline({0, 0}, {0, fromMm(5)}).empty());

    const std::vector<Point> soft = rectangleOutline({0, 0}, {fromMm(50), fromMm(30)}, fromMm(3));
    REQUIRE(std::abs(areaOf(soft) - (1500 - (4 - 3.14159265) * 9)) < 0.1);
    REQUIRE(outlineSize(soft).width() == fromMm(50));
    REQUIRE(outlineSize(soft).height() == fromMm(30));
    REQUIRE_FALSE(outlineSize(soft).rectangle);
    // More than fits: the short sides become half circles.
    const std::vector<Point> slot = rectangleOutline({0, 0}, {fromMm(50), fromMm(30)}, fromMm(100));
    REQUIRE(std::abs(areaOf(slot) - (20 * 30 + 3.14159265 * 225)) < 0.5);
    REQUIRE_FALSE(crossesItself(slot));

    for (double mm : {0.5, 5.0, 40.0, 300.0}) {
        const std::vector<Point> ring = circleOutline({fromMm(7), fromMm(-3)}, fromMm(mm));
        REQUIRE(ring.size() % 4 == 0);
        REQUIRE(outlineSize(ring).width() == fromMm(2 * mm));
        REQUIRE(outlineSize(ring).height() == fromMm(2 * mm));
        REQUIRE(outlineSize(ring).circle);
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const Point a = ring[i], b = ring[(i + 1) % ring.size()];
            const double middle = std::hypot(toMm(a.x + b.x) / 2 - 7, toMm(a.y + b.y) / 2 + 3);
            REQUIRE(mm - middle < 0.006);
        }
    }
    // An L: the corner that goes inwards is rounded the other way, and nothing is lost from its size.
    const std::vector<Point> corner = {{0, 0}, {fromMm(40), 0}, {fromMm(40), fromMm(20)}, {fromMm(20), fromMm(20)}, {fromMm(20), fromMm(40)}, {0, fromMm(40)}};
    const std::vector<Point> round = roundedOutline(corner, fromMm(2));
    REQUIRE(std::abs(areaOf(round) - (1200 - 4 * (4 - 3.14159265))) < 0.1);
    REQUIRE_FALSE(crossesItself(round));
}

TEST_CASE("Lines drawn on Edge.Cuts that close become the outline and its cutouts") {
    Board board;
    const auto line = [](double x0, double y0, double x1, double y1) {
        FootprintGraphic drawing;
        drawing.layer = DrawLayer::Edge;
        drawing.a = {fromMm(x0), fromMm(y0)}, drawing.b = {fromMm(x1), fromMm(y1)};
        return drawing;
    };
    board.drawings = {line(0, 0, 60, 0), line(60, 40, 60, 0), line(60, 40, 0, 40)};
    REQUIRE_FALSE(outlineFromEdgeDrawings(board));
    REQUIRE(board.drawings.size() == 3);
    REQUIRE(board.outline.empty());
    FootprintGraphic hole;
    hole.kind = FootprintGraphic::Kind::Circle;
    hole.layer = DrawLayer::Edge;
    hole.a = {fromMm(30), fromMm(20)};
    hole.radius = fromMm(5);
    FootprintGraphic silk = line(1, 1, 5, 5);
    silk.layer = DrawLayer::Silkscreen;
    board.drawings.push_back(line(0, 40, 0, 0));
    board.drawings.push_back(hole);
    board.drawings.push_back(silk);
    REQUIRE(outlineFromEdgeDrawings(board));
    REQUIRE(outlineSize(board.outline).rectangle);
    REQUIRE(outlineSize(board.outline).width() == fromMm(60));
    REQUIRE(board.cutouts.size() == 1);
    REQUIRE(board.drawings.size() == 1);
    // One more inside the board is an opening too; one around it is the new outline.
    hole.a = {fromMm(10), fromMm(10)};
    hole.radius = fromMm(2);
    board.drawings.push_back(hole);
    REQUIRE(outlineFromEdgeDrawings(board));
    REQUIRE(board.cutouts.size() == 2);
    REQUIRE(outlineSize(board.outline).rectangle);
    hole.a = {fromMm(30), fromMm(20)};
    hole.radius = fromMm(50);
    board.drawings.push_back(hole);
    REQUIRE(outlineFromEdgeDrawings(board));
    REQUIRE(outlineSize(board.outline).circle);
}

TEST_CASE("The first shape on Edge.Cuts takes the place of the outline a new board starts with") {
    Board board;
    board.setRectangularOutline(fromMm(100), fromMm(80));
    board.presetOutline = board.outline;
    REQUIRE(board.outlineIsPreset());
    const auto circle = [](double x, double y, double radius) {
        FootprintGraphic drawing;
        drawing.kind = FootprintGraphic::Kind::Circle;
        drawing.layer = DrawLayer::Edge;
        drawing.a = {fromMm(x), fromMm(y)};
        drawing.radius = fromMm(radius);
        return drawing;
    };
    // It is kept through a file.
    Board read = ctrleda::io::readBoard(ctrleda::io::writeBoard(board));
    REQUIRE(read.outlineIsPreset());
    board.drawings.push_back(circle(50, 40, 20));
    REQUIRE(outlineFromEdgeDrawings(board) == EdgeOutline);
    REQUIRE(outlineSize(board.outline).circle);
    REQUIRE_FALSE(board.outlineIsPreset());
    // The next one inside is an opening, and an opening can be made the outline.
    board.drawings.push_back(circle(50, 40, 5));
    REQUIRE(outlineFromEdgeDrawings(board) == EdgeOpening);
    REQUIRE(board.cutouts.size() == 1);
    board.cutouts.push_back(rectangleOutline({fromMm(60), fromMm(38)}, {fromMm(64), fromMm(42)}));
    REQUIRE(outlineFromCutout(board, 0).empty());
    REQUIRE(outlineSize(board.outline).width() == fromMm(10));
    REQUIRE(board.cutouts.empty());   // the other one lay beside it

    // Round the parts of a board it is no opening: they would fall out.
    Board made;
    made.setRectangularOutline(fromMm(100), fromMm(80));
    Footprint part = basicFootprints().at("R_0603");
    part.position = {fromMm(50), fromMm(40)};
    made.footprints.push_back(part);
    made.drawings.push_back(circle(50, 40, 20));
    REQUIRE(outlineFromEdgeDrawings(made) == EdgeOutline);
    REQUIRE(made.cutouts.empty());
}

TEST_CASE("Where lines on Edge.Cuts do not meet is told") {
    Board board;
    const auto line = [&](double x0, double y0, double x1, double y1) {
        FootprintGraphic drawing;
        drawing.layer = DrawLayer::Edge;
        drawing.a = {fromMm(x0), fromMm(y0)}, drawing.b = {fromMm(x1), fromMm(y1)};
        board.drawings.push_back(drawing);
    };
    line(0, 0, 60, 0), line(60, 0, 60, 40), line(60, 40, 0, 40), line(0, 40, 0, 0.3);
    REQUIRE(outlineFromEdgeDrawings(board) == EdgeNothing);
    REQUIRE(openEdgeEnds(board).size() == 2);
    const auto report = ctrleda::drc::check(board);
    int told = 0;
    for (const auto& violation : report.violations) {
        if (violation.type != "open_outline") continue;
        ++told;
        REQUIRE(violation.actualMm > 0.299);
        REQUIRE(violation.actualMm < 0.301);
    }
    REQUIRE(told == 2);
    // A hundredth of a millimetre is no gap.
    board.drawings.back().b = {0, fromMm(0.009)};
    REQUIRE(openEdgeEnds(board).empty());
    REQUIRE(outlineFromEdgeDrawings(board) == EdgeOutline);
    REQUIRE(board.drawings.empty());
}

TEST_CASE("PCI Express edge connectors by the specification") {
    const std::map<int, int> positions = {{1, 18}, {4, 32}, {8, 49}, {16, 82}};
    const std::map<int, double> widths = {{1, 20.3}, {4, 34.3}, {8, 51.3}, {16, 84.3}};
    for (const auto& [lanes, count] : positions) {
        const EdgeConnector connector = pciExpress(lanes);
        REQUIRE(connector.positions == count);
        const Footprint footprint = edgeFootprint(connector);
        REQUIRE(footprint.pads.size() == static_cast<std::size_t>(2 * count));
        const SymbolDef symbol = edgeSymbol(connector);
        std::map<std::string, std::string> names;
        for (const SymbolPin& pin : symbol.pins) names[pin.number] = pin.name;
        REQUIRE(names.size() == footprint.pads.size());
        for (const Pad& pad : footprint.pads) {
            REQUIRE(names.count(pad.name));
            REQUIRE(pad.opposite == (pad.name[0] == 'A'));
            // Two millimetres and one of pitch between 11 and 12: there is the key.
            const int number = std::stoi(pad.name.substr(1));
            REQUIRE(pad.offset.x == fromMm(number - 1 + (number > 11 ? 2 : 0)));
        }
        // Each lane once, plus and minus beside each other, the presence contacts where the slot looks for them.
        std::set<std::string> signals;
        for (const auto& [number, name] : names) if (name.rfind("PE", 0) == 0 && name != "~{PERST}") REQUIRE(signals.insert(name).second);
        REQUIRE(signals.size() == static_cast<std::size_t>(4 * lanes));
        for (int lane = 0; lane < lanes; ++lane) {
            for (const std::string side : {"A", "B"}) {
                const std::string start = (side == "A" ? "PER" : "PET") + std::to_string(lane);
                int plus = 0, minus = 0;
                for (const auto& [number, name] : names) {
                    if (name == start + "+") {
                        plus = std::stoi(number.substr(1));
                        REQUIRE(number.substr(0, 1) == side);
                    }
                    if (name == start + "-") minus = std::stoi(number.substr(1));
                }
                REQUIRE(minus == plus + 1);
                // A ground on both sides of the pair.
                const auto grounded = [&](int number) { return names[side + std::to_string(number)] == "GND"; };
                REQUIRE(grounded(plus - 1));
                REQUIRE(grounded(minus + 1));
            }
        }
        REQUIRE(names["A1"] == "~{PRSNT1}");
        REQUIRE(names["B17"] == "~{PRSNT2}");
        REQUIRE(names["A11"] == "~{PERST}");
        REQUIRE(names["A13"] == "REFCLK+");
        if (lanes >= 4) REQUIRE(names["B31"] == "~{PRSNT2}");
        if (lanes >= 8) REQUIRE(names["B48"] == "~{PRSNT2}");
        if (lanes >= 16) REQUIRE(names["B81"] == "~{PRSNT2}");
        const std::vector<Point> tab = edgeTab(connector);
        REQUIRE(std::abs(toMm(tab.back().x - tab.front().x) - widths.at(lanes)) < 1e-9);
        EdgeConnector again;
        REQUIRE(edgeConnectorOf(footprint, again));
        REQUIRE(again.positions == count);
        REQUIRE(edgeTab(again) == tab);
        REQUIRE(edgeConnectorTrouble(connector).empty());
    }
    EdgeConnector none;
    REQUIRE_FALSE(edgeConnectorOf(basicFootprints().at("TestPoint_Pad_D1.0mm"), none));
}

namespace {
// One of the user's own: one side, a key after the third contact.
EdgeConnector ownConnector() {
    EdgeConnector own = edgeFingers(8, fromMm(3.96));
    own.name = "MyBus";
    own.bothSides = false;
    own.fingerWidth = fromMm(2);
    own.fingerLength = fromMm(6);
    own.depth = fromMm(11);
    own.keyAfter = 3;
    own.keyExtra = fromMm(1);
    own.keyWidth = fromMm(1.5);
    own.names = {"VCC", "GND", "SCL", "SDA", "", "", "IRQ", "RST"};
    own.shortFingers = {"8"};
    return own;
}
}  // namespace

TEST_CASE("An edge connector of one's own") {
    const EdgeConnector own = ownConnector();
    REQUIRE(edgeConnectorTrouble(own).empty());
    const Footprint footprint = edgeFootprint(own);
    REQUIRE(footprint.pads.size() == 8);
    REQUIRE(footprint.pads[0].name == "1");
    REQUIRE(footprint.pads[7].height < footprint.pads[6].height);
    const SymbolDef symbol = edgeSymbol(own);
    REQUIRE(symbol.pins.size() == 8);
    REQUIRE(symbol.pins[3].name == "SDA");
    EdgeConnector again;
    REQUIRE(edgeConnectorOf(footprint, again));
    REQUIRE(edgeTab(again) == edgeTab(own));
    REQUIRE_FALSE(again.bothSides);

    const auto broken = [&](auto change) {
        EdgeConnector bad = own;
        change(bad);
        return !edgeConnectorTrouble(bad).empty();
    };
    REQUIRE(broken([](EdgeConnector& c) { c.fingerWidth = c.pitch; }));
    REQUIRE(broken([](EdgeConnector& c) { c.depth = fromMm(5); }));
    REQUIRE(broken([](EdgeConnector& c) { c.keyWidth = fromMm(4); }));
    REQUIRE(broken([](EdgeConnector& c) { c.keyAfter = 8; }));
    REQUIRE(broken([](EdgeConnector& c) { c.sideMargin = 0; }));
    REQUIRE(broken([](EdgeConnector& c) { c.chamfer = fromMm(9); }));
    REQUIRE(broken([](EdgeConnector& c) { c.positions = 0; }));
}

TEST_CASE("An edge connector on every side: tab in the outline, clean check, in the files but not in the lists") {
    for (const EdgeConnector& connector : {pciExpress(1), pciExpress(16), edgeFingers(10, fromMm(2.54)), edgeFingers(25, fromMm(1.27)), ownConnector()}) {
        for (const BoardSide side : {BoardSide::Bottom, BoardSide::Top, BoardSide::Left, BoardSide::Right}) {
            for (const bool clockwise : {false, true}) {
                Board board;
                board.outline = rectangleOutline({0, 0}, {fromMm(110), fromMm(100)}, clockwise ? fromMm(3) : 0);
                if (clockwise) std::reverse(board.outline.begin(), board.outline.end());
                const double before = std::abs(areaOf(board.outline));
                INFO(connector.name << " side " << static_cast<int>(side) << (clockwise ? " clockwise" : ""));
                REQUIRE(addEdgeConnector(board, connector, side, fromMm(4), "J1").empty());
                REQUIRE_FALSE(crossesItself(board.outline));
                // The board grew by the tab without its key.
                Board alone;
                alone.outline = edgeTab(connector);
                REQUIRE(std::abs(std::abs(areaOf(board.outline)) - before - std::abs(areaOf(alone.outline))) < 0.01);
                const Footprint& made = board.footprints.at(0);
                REQUIRE(made.locked);
                for (const Pad& pad : made.pads) REQUIRE(insidePolygon(toVec(padPosition(made, pad)), board.outline));
                Zone ground;
                ground.net = board.addNet("GND");
                ground.layer = 0;
                ground.outline = board.outline;
                board.zones.push_back(ground);
                fillZones(board);
                const drc::Report report = drc::check(board);
                for (const drc::Violation& violation : report.violations) {
                    INFO(violation.type << " " << violation.message);
                    REQUIRE(violation.type != "outside_board");
                    REQUIRE(violation.type != "edge_clearance");
                    REQUIRE(violation.type != "clearance");
                    REQUIRE(violation.type != "short");
                }
                // No solder mask is left between the fingers.
                const auto openings = std::count_if(made.graphics.begin(), made.graphics.end(), [](const FootprintGraphic& g) { return g.layer == DrawLayer::Mask && g.kind == FootprintGraphic::Kind::Polygon; });
                REQUIRE(openings == (connector.bothSides ? 2 : 1));
                REQUIRE(io::bomCsv(board).find("J1") == std::string::npos);
                REQUIRE(io::placementCsv(board).find("J1") == std::string::npos);
                // Twice it cannot go there.
                REQUIRE_FALSE(addEdgeConnector(board, connector, side, 0, "J1").empty());
                Board again = io::readBoard(io::writeBoard(board));
                REQUIRE(isEdgeConnector(again.footprints.at(0)));
                REQUIRE(again.outline == board.outline);
                // Another outline: the connector goes along to the same side. Taken off, nothing of it is left.
                REQUIRE(outlineSize(outlineWithoutTabs(board)).width() == fromMm(110));
                REQUIRE(std::abs(std::abs(areaOf(outlineWithoutTabs(board))) - before) < 0.001);
                REQUIRE(replaceOutline(board, rectangleOutline({0, 0}, {fromMm(130), fromMm(120)})).empty());
                REQUIRE(board.footprints.size() == 1);
                REQUIRE(board.keepouts.size() == 1);
                REQUIRE(board.footprints[0].rotation == again.footprints[0].rotation);
                REQUIRE(std::abs(std::abs(areaOf(board.outline)) - 15600 - std::abs(areaOf(alone.outline))) < 0.01);
                for (const Pad& pad : board.footprints[0].pads) REQUIRE(insidePolygon(toVec(padPosition(board.footprints[0], pad)), board.outline));
                REQUIRE_FALSE(replaceOutline(board, circleOutline({0, 0}, fromMm(40))).empty());
                REQUIRE_FALSE(board.footprints[0].locked);
                REQUIRE(board.keepouts.empty());
                removeEdgeConnector(again, 0);
                REQUIRE(again.footprints.empty());
                REQUIRE(again.keepouts.empty());
                REQUIRE(std::abs(std::abs(areaOf(again.outline)) - before) < 0.001);
            }
        }
    }
    // Two beside each other, and both go along with the outline.
    Board two;
    two.setRectangularOutline(fromMm(120), fromMm(60));
    REQUIRE(addEdgeConnector(two, pciExpress(1), BoardSide::Bottom, fromMm(-40), "J1").empty());
    REQUIRE(addEdgeConnector(two, pciExpress(4), BoardSide::Bottom, 0, "J2").empty());
    REQUIRE(outlineWithoutTabs(two).size() == 4);
    REQUIRE(replaceOutline(two, rectangleOutline({0, 0}, {fromMm(140), fromMm(60)}, fromMm(2))).empty());
    REQUIRE_FALSE(crossesItself(two.outline));
    REQUIRE(outlineSize(two.outline).height() > fromMm(60));
    REQUIRE(two.keepouts.size() == 2);
    // A tab as wide as the board takes no corner of the board away with it.
    Board narrow;
    narrow.setRectangularOutline(fromMm(20.3), fromMm(60));
    REQUIRE(addEdgeConnector(narrow, pciExpress(1), BoardSide::Bottom, 0, "J1").empty());
    REQUIRE(outlineSize(outlineWithoutTabs(narrow)).rectangle);

    Board small;
    small.setRectangularOutline(fromMm(50), fromMm(50));
    const std::string trouble = addEdgeConnector(small, pciExpress(16), BoardSide::Bottom, 0, "J1");
    REQUIRE(trouble.find("84.3") != std::string::npos);
    REQUIRE(small.outline.size() == 4);
    REQUIRE(small.footprints.empty());
    // One that came from the schematic keeps its nets.
    Footprint loose = edgeFootprint(pciExpress(1));
    loose.reference = "J5";
    loose.position = {fromMm(200), 0};
    const int net = small.addNet("+12V");
    for (Pad& pad : loose.pads) if (pad.name == "B1") pad.net = net;
    small.footprints.push_back(loose);
    REQUIRE(addEdgeConnector(small, pciExpress(1), BoardSide::Bottom, 0, "J5").empty());
    REQUIRE(small.footprints.size() == 1);
    REQUIRE(std::any_of(small.footprints[0].pads.begin(), small.footprints[0].pads.end(), [&](const Pad& pad) { return pad.name == "B1" && pad.net == net; }));
}

TEST_CASE("Screw holes in the corners and in the lists") {
    Board board;
    board.outline = rectangleOutline({0, 0}, {fromMm(80), fromMm(50)}, fromMm(3));
    const std::vector<Point> places = cornerPlaces(board, fromMm(4));
    REQUIRE(places.size() == 4);
    REQUIRE(cornerPlaces(board, fromMm(30)).empty());
    const int ground = board.addNet("GND");
    for (std::size_t i = 0; i < 4; ++i) {
        Footprint hole = screwHole("M3", 3.2, 6.4, i == 0 ? ScrewHole::Bare : i == 1 ? ScrewHole::Ring : ScrewHole::RingWithVias);
        hole.reference = freeReference(board, "H");
        hole.position = places[i];
        for (Pad& pad : hole.pads) if (pad.type != PadType::Mechanical) pad.net = ground;
        board.footprints.push_back(hole);
    }
    REQUIRE(board.footprints[3].reference == "H4");
    REQUIRE(board.footprints[0].name == "MountingHole_3.2mm_M3");
    REQUIRE(board.footprints[2].name == "MountingHole_3.2mm_M3_Pad_Via");
    REQUIRE(board.footprints[2].pads.size() == 9);
    for (const drc::Violation& violation : drc::check(board).violations) {
        INFO(violation.type << " " << violation.message);
        REQUIRE(violation.type == "unconnected");
    }
    REQUIRE(io::bomCsv(board).find("H1") == std::string::npos);
    REQUIRE(io::bomCsv(board).find("H3") == std::string::npos);
    REQUIRE(io::placementCsv(board).find("H2") == std::string::npos);
    // A circle has no corners a hole could go to.
    board.outline = circleOutline({0, 0}, fromMm(20));
    REQUIRE(cornerPlaces(board, fromMm(3)).empty());
}

TEST_CASE("A connector goes to the edge with its opening outwards") {
    // Pads at the top of the body, the opening at its bottom.
    Footprint plug;
    plug.reference = "J1";
    for (int i = 0; i < 4; ++i) {
        Pad pad;
        pad.name = std::to_string(i + 1);
        pad.width = fromMm(0.5), pad.height = fromMm(1);
        pad.offset = {fromMm(i - 1.5), fromMm(3)};
        plug.pads.push_back(pad);
    }
    FootprintGraphic body;
    body.kind = FootprintGraphic::Kind::Polygon;
    body.layer = DrawLayer::Fabrication;
    body.points = {{fromMm(-4), fromMm(-4)}, {fromMm(4), fromMm(-4)}, {fromMm(4), fromMm(3)}, {fromMm(-4), fromMm(3)}};
    plug.graphics.push_back(body);
    const auto reach = [&](const Footprint& part) {
        Board only;
        only.footprints.push_back(part);
        OutlineSize box;
        std::vector<Point> all;
        for (const PlacedGraphic& graphic : placedGraphics(only)) all.insert(all.end(), graphic.points.begin(), graphic.points.end());
        return outlineSize(all);
    };
    for (const bool back : {false, true}) {
        for (const bool clockwise : {false, true}) {
            Board board;
            board.outline = rectangleOutline({0, 0}, {fromMm(60), fromMm(40)}, fromMm(2));
            if (clockwise) std::reverse(board.outline.begin(), board.outline.end());
            plug.side = back ? Side::Back : Side::Front;
            plug.rotation = 45;
            for (const Point at : {Point{fromMm(30), fromMm(6)}, Point{fromMm(52), fromMm(20)}, Point{fromMm(30), fromMm(33)}, Point{fromMm(7), fromMm(20)}}) {
                board.footprints = {plug};
                board.footprints[0].position = at;
                REQUIRE(putAtEdge(board, 0, fromMm(0.5)));
                const Footprint& part = board.footprints[0];
                const OutlineSize box = reach(part);
                const Point pads{(padPosition(part, part.pads[0]).x + padPosition(part, part.pads[3]).x) / 2, (padPosition(part, part.pads[0]).y + padPosition(part, part.pads[3]).y) / 2};
                INFO("at " << toMm(at.x) << " " << toMm(at.y) << " back " << back << " rotation " << part.rotation << " box " << toMm(box.low.x) << " " << toMm(box.low.y) << " " << toMm(box.high.x) << " " << toMm(box.high.y));
                if (at.y == fromMm(6)) REQUIRE((box.low.y == -fromMm(0.5) && pads.y > fromMm(6)));
                else if (at.y == fromMm(33)) REQUIRE((box.high.y == fromMm(40.5) && pads.y < fromMm(34)));
                else if (at.x == fromMm(52)) REQUIRE((box.high.x == fromMm(60.5) && pads.x < fromMm(54)));
                else REQUIRE((box.low.x == -fromMm(0.5) && pads.x > fromMm(6)));
            }
            board.footprints[0].locked = true;
            REQUIRE_FALSE(putAtEdge(board, 0, 0));
        }
    }
}

TEST_CASE("The outline, screw holes and edge connectors over MCP", "[mcp]") {
    mcp::Server server;
    call(server, "board_new", {{"name", "card"}, {"width", 10}, {"height", 10}});
    call(server, "board_outline_set", {{"shape", "rectangle"}, {"width", 100}, {"height", 60}, {"corner_radius", 2}});
    json info = call(server, "board_info", json::object());
    REQUIRE(info.dump().find("100") != std::string::npos);
    json holes = call(server, "screw_holes_add", {{"screw", "M3"}, {"kind", "ring_with_vias"}, {"net", "GND"}});
    REQUIRE(holes["added"].size() == 4);
    json edge = call(server, "edge_connector_add", {{"type", "pcie_x4"}});
    REQUIRE(edge["reference"] == "J1");
    REQUIRE(edge["footprint"] == "PCIe_x4_CardEdge");
    call(server, "edge_connector_add", {{"type", "pcie_x16"}, {"side", "right"}}, true);
    json own = call(server, "edge_connector_add", {{"type", "fingers"}, {"positions", 6}, {"pitch", 3}, {"finger_width", 1.5}, {"both_sides", false}, {"key_after", 2},
                                                   {"key_width", 1}, {"side", "top"}, {"name", "MyBus"}, {"signals", json::array({"A", "B"})}});
    REQUIRE(own["footprint"] == "MyBus");
    REQUIRE(call(server, "symbol_list", {{"filter", "MyBus"}})["total"] == 1);
    call(server, "edge_connector_add", {{"type", "fingers"}, {"positions", 6}, {"pitch", 1}, {"finger_width", 2}, {"side", "left"}}, true);
    call(server, "board_outline_set", {{"shape", "circle"}, {"x", 50}, {"y", 30}, {"diameter", 6}, {"cutout", true}});
    call(server, "board_outline_set", {{"shape", "polygon"}, {"points", json::array({json::array({0, 0}), json::array({5, 5})})}}, true);
    call(server, "undo", json::object());
}

TEST_CASE("An enclosure of the library gives the board its shape and holes") {
    std::vector<Footprint> footprints;
    std::vector<SymbolDef> symbols;
    const std::string folder = CTRLEDA_TEST_DATA "/../../libraries/Enclosures/packs/Hammond_1551V/Hammond_1551V";
    if (!std::filesystem::exists(folder + ".ctrllib")) SKIP("the enclosures are not here");
    ctrleda::io::readLibraryParts(ctrleda::io::readTextFile(folder + ".ctrllib"), footprints, symbols);
    ctrleda::io::ModelFile models(folder + ".ctrlmodels");
    REQUIRE(footprints.size() == 21);
    REQUIRE(symbols.size() == 21);
    struct Type { const char* name; double boardX, boardY, holesX, holesY, sizeX, sizeY; };
    // As written on the drawings of Hammond.
    const Type types[] = {{"1551V1", 34, 34, 23, 23, 40, 40},   {"1551V2", 74, 34, 58, 23, 80, 40}, {"1551V3", 54, 54, 29, 38, 60, 60},
                          {"1551V4", 74, 74, 49, 58, 80, 80},   {"1551V11", 39, 39, 20, 20, 45, 45}, {"1551V12", 54, 54, 30, 30, 60, 60},
                          {"1551V13", 73.5, 73.5, 45, 45, 80, 80}};
    for (const Type& type : types) {
        for (const char* colour : {"BK", "GY", "WH"}) {
            CAPTURE(type.name, colour);
            const std::string name = std::string("Hammond_") + type.name + colour;
            const auto found = std::find_if(footprints.begin(), footprints.end(), [&](const Footprint& f) { return f.name == name; });
            REQUIRE(found != footprints.end());
            REQUIRE(isEnclosure(*found));
            Board board;
            board.setRectangularOutline(fromMm(100), fromMm(80));
            Footprint box = *found;
            box.reference = "MP1";
            box.model = models.load(box.modelName);
            REQUIRE(box.model);
            box.position = {fromMm(300), 0};   // beside the board, as parts from the schematic come: it goes to its middle
            board.footprints.push_back(box);
            REQUIRE(seatEnclosures(board));
            REQUIRE(board.footprints[0].locked);
            REQUIRE(board.footprints[0].position == Point{fromMm(50), fromMm(40)});
            const OutlineSize size = outlineSize(board.outline);
            // The notches of the round boards do not reach their sides, but the top and the bottom.
            REQUIRE(std::abs(toMm(size.width()) - type.boardX) < 0.02);
            REQUIRE(toMm(size.height()) <= type.boardY + 0.001);
            REQUIRE(toMm(size.height()) > type.boardY - 1.7);
            REQUIRE(box.pads.size() == 4);
            for (const Pad& pad : box.pads) {
                REQUIRE(std::abs(std::abs(toMm(pad.offset.x)) - type.holesX / 2) < 1e-6);
                REQUIRE(std::abs(std::abs(toMm(pad.offset.y)) - type.holesY / 2) < 1e-6);
            }
            const Mesh3& mesh = *box.model;
            REQUIRE(std::abs(mesh.max[0] - mesh.min[0] - type.sizeX) < 0.05);
            REQUIRE(std::abs(mesh.max[1] - mesh.min[1] - type.sizeY) < 0.05);
            REQUIRE(std::abs(mesh.max[2] - mesh.min[2] - 20.3) < 0.05);
            // Once is enough: the outline may be changed after that. It can be asked for again.
            REQUIRE_FALSE(seatEnclosures(board));
            const auto shape = board.outline;
            board.outline = rectangleOutline({fromMm(40), fromMm(30)}, {fromMm(60), fromMm(50)});
            REQUIRE_FALSE(seatEnclosures(board));
            REQUIRE(outlineFromFootprint(board, 0));
            REQUIRE(board.outline == shape);
            for (const auto& violation : ctrleda::drc::check(board).violations) {
                CAPTURE(violation.type, violation.message);
                REQUIRE(violation.severity != core::Severity::Error);
            }
        }
    }
}

TEST_CASE("A part fits into an enclosure or runs into its cover") {
    std::vector<Footprint> footprints;
    std::vector<SymbolDef> symbols;
    const std::string folder = CTRLEDA_TEST_DATA "/../../libraries/Enclosures/packs/Hammond_1551V/Hammond_1551V";
    if (!std::filesystem::exists(folder + ".ctrllib")) SKIP("the enclosures are not here");
    ctrleda::io::readLibraryParts(ctrleda::io::readTextFile(folder + ".ctrllib"), footprints, symbols);
    ctrleda::io::ModelFile models(folder + ".ctrlmodels");
    Board board;
    board.setRectangularOutline(fromMm(100), fromMm(80));
    Footprint box = *std::find_if(footprints.begin(), footprints.end(), [](const Footprint& f) { return f.name == "Hammond_1551V3BK"; });
    box.reference = "MP1", box.position = {fromMm(50), fromMm(40)}, box.model = models.load(box.modelName);
    board.footprints.push_back(box);
    seatEnclosures(board);
    const auto part = [](float height) {
        Mesh3 mesh;
        const float s = 4;
        for (const auto& [ax, ay, bx, by] : {std::array<float, 4>{-s, -s, s, -s}, {s, -s, s, s}, {s, s, -s, s}, {-s, s, -s, -s}}) {
            for (float v : {ax, ay, 0.f, bx, by, 0.f, bx, by, height, ax, ay, 0.f, bx, by, height, ax, ay, height}) mesh.vertices.push_back(v);
        }
        mesh.colours.assign(mesh.vertices.size() / 9, 0x202020);
        return finishMesh(mesh);
    };
    Footprint tall = basicFootprints().at("R_0603");
    tall.reference = "C1", tall.position = {fromMm(50), fromMm(40)};
    tall.model = part(9.0f);
    board.footprints.push_back(tall);
    REQUIRE(findCollisions(board).empty());          // 9.7 mm are free above the board
    board.footprints[1].model = part(10.5f);
    REQUIRE(findCollisions(board).size() == 1);
}

TEST_CASE("An enclosure drawn in the schematic comes to the board with its shape") {
    if (!std::filesystem::exists(CTRLEDA_TEST_DATA "/../../libraries/Enclosures/packs")) SKIP("the enclosures are not here");
    mcp::Session session;
    mcp::Server server(session);
    call(server, "board_new", {{"name", "box"}, {"width", 100}, {"height", 80}});
    call(server, "library_open", {{"path", CTRLEDA_TEST_DATA "/../../libraries/Enclosures/packs/Hammond_1551V/Hammond_1551V.ctrllib"}});
    call(server, "sch_place", {{"symbol", "1551V11WH"}, {"reference", "MP1"}, {"x", 50}, {"y", 50}});
    call(server, "sch_to_board", json::object());
    const Board& board = session.board;
    REQUIRE(board.footprints.size() == 1);
    REQUIRE(board.footprints[0].model);
    REQUIRE(board.footprints[0].locked);
    REQUIRE(std::abs(toMm(outlineSize(board.outline).width()) - 39) < 0.02);
    REQUIRE(insidePolygon(toVec(board.footprints[0].position), board.outline));
    // Once more: nothing moves and nothing is taken again.
    const auto outline = board.outline;
    call(server, "sch_to_board", json::object());
    REQUIRE(board.outline == outline);
    REQUIRE(board.footprints.size() == 1);
    // Placed by an agent, and through a file.
    call(server, "board_new", {{"name", "box"}, {"width", 100}, {"height", 80}});
    const json placed = call(server, "footprint_place", {{"reference", "MP1"}, {"footprint", "Hammond_1551V2GY"}, {"x", 50}, {"y", 40}});
    REQUIRE(placed.contains("board"));
    REQUIRE(outlineSize(board.outline).width() == fromMm(74));
    REQUIRE(outlineSize(board.outline).height() == fromMm(34));
    // Something to buy, nothing for the machine that places parts.
    REQUIRE(call(server, "export_bom", json::object()).dump().find("1551V2GY") != std::string::npos);
    REQUIRE(call(server, "export_placement", json::object()).dump().find("MP1") == std::string::npos);
    const Board read = io::readBoard(io::writeBoard(board));
    REQUIRE(read.outline == board.outline);
    REQUIRE(isEnclosure(read.footprints[0]));
    REQUIRE(boardOf(read.footprints[0]) == board.outline);
}

TEST_CASE("An enclosure takes several boards, each in its place") {
    std::vector<Footprint> footprints;
    std::vector<SymbolDef> symbols;
    const std::string folder = CTRLEDA_TEST_DATA "/../../libraries/Enclosures/packs/apra_Rail_DB/apra_Rail_DB";
    if (!std::filesystem::exists(folder + ".ctrllib")) SKIP("the enclosures are not here");
    ctrleda::io::readLibraryParts(ctrleda::io::readTextFile(folder + ".ctrllib"), footprints, symbols);
    ctrleda::io::ModelFile models(folder + ".ctrlmodels");
    REQUIRE(footprints.size() == 56);
    REQUIRE(symbols.size() == 70);
    // A block as large as the board of a place, for the collision check: against the walls it has to be free.
    const auto slab = [](double w, double h, double from, double to) {
        Mesh3 mesh;
        const float x = static_cast<float>(w / 2), y = static_cast<float>(h / 2), a = static_cast<float>(from), b = static_cast<float>(to);
        const float p[8][3] = {{-x, -y, a}, {x, -y, a}, {-x, y, a}, {x, y, a}, {-x, -y, b}, {x, -y, b}, {-x, y, b}, {x, y, b}};
        const int faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (const auto& f : faces) for (int k : {0, 1, 2, 0, 2, 3}) mesh.vertices.insert(mesh.vertices.end(), {p[f[k]][0], p[f[k]][1], p[f[k]][2]});
        mesh.colours.assign(mesh.vertices.size() / 9, 0x202020);
        return finishMesh(mesh);
    };
    for (const Footprint& footprint : footprints) {
        REQUIRE(isEnclosure(footprint));
        REQUIRE(footprint.places.size() == 10);
        for (int place = 0; place < 10; ++place) {
            CAPTURE(footprint.name, place);
            Board board;
            board.setRectangularOutline(fromMm(100), fromMm(80));
            Footprint box = footprint;
            box.reference = "MP1", box.position = {fromMm(50), fromMm(40)};
            box.model = models.load(box.modelName);
            REQUIRE(box.model);
            board.footprints.push_back(box);
            REQUIRE(takePlace(board, 0, place));
            const OutlineSize size = outlineSize(board.outline);
            REQUIRE(size.rectangle);
            REQUIRE(board.footprints[0].pads.size() == (place != 0 ? 0 : footprint.name.starts_with("apra_449-380") ? 4 : 2));   // the domes are for PCB1
            Footprint part = basicFootprints().at("R_0603");
            part.reference = "U1", part.position = board.footprints[0].position;
            part.model = slab(toMm(size.width()) - 0.02, toMm(size.height()) - 0.02, -toMm(board.thickness), 0);
            board.footprints.push_back(part);
            // PCB6 stands behind ribs of the cover 0.5 mm wide, which reach over its edges, and has the holders' place:
            // the parts on it are clear of both.
            if (place >= 8) board.footprints[1].model = slab(toMm(size.width()) - 1, 20, 0, 2.2);
            REQUIRE(findCollisions(board).empty());
            if (place >= 8) continue;
            board.footprints[1].model = slab(toMm(size.width()) + 6, 5, -1, 0);   // wider than the room: into the walls
            REQUIRE(findCollisions(board).size() == 1);
        }
    }
}

TEST_CASE("Boards of one enclosure see each other") {
    std::vector<Footprint> footprints;
    std::vector<SymbolDef> symbols;
    const std::string folder = CTRLEDA_TEST_DATA "/../../libraries/Enclosures/packs/apra_Rail_DB/apra_Rail_DB";
    if (!std::filesystem::exists(folder + ".ctrllib")) SKIP("the enclosures are not here");
    ctrleda::io::readLibraryParts(ctrleda::io::readTextFile(folder + ".ctrllib"), footprints, symbols);
    ctrleda::io::ModelFile models(folder + ".ctrlmodels");
    const std::filesystem::path work = std::filesystem::temp_directory_path() / "ctrleda-enclosure";
    std::filesystem::remove_all(work);
    std::filesystem::create_directories(work);
    Board board;
    board.copperLayers = 4;
    Footprint box = *std::find_if(footprints.begin(), footprints.end(), [](const Footprint& f) { return f.name == "apra_449-360-50"; });
    box.reference = "MP1", box.model = models.load(box.modelName);
    board.footprints.push_back(box);
    REQUIRE(takePlace(board, 0, 0));
    REQUIRE(toMm(outlineSize(board.outline).width()) == 102.0);
    REQUIRE(toMm(outlineSize(board.outline).height()) == 86.0);

    // A new board for the upper level, and one standing at the end; both know this one, and the second the first.
    Board upper = boardForPlace(board, 0, 3, "main.ctrlboard");
    REQUIRE(upper.copperLayers == 4);
    REQUIRE(toMm(outlineSize(upper.outline).height()) == 56.6);
    REQUIRE(upper.footprints[0].neighbours.size() == 1);
    REQUIRE(upper.footprints[0].neighbours[0].place == "PCB1");
    ctrleda::io::saveBoard(upper, (work / "upper.ctrlboard").string());
    board.footprints[0].neighbours.push_back({"PCB3 upper", "upper.ctrlboard", nullptr});
    const Board end = boardForPlace(board, 0, 8, "main.ctrlboard");
    REQUIRE(end.footprints[0].neighbours.size() == 2);
    ctrleda::io::saveBoard(end, (work / "end.ctrlboard").string());
    board.footprints[0].neighbours.push_back({"PCB6 left", "end.ctrlboard", nullptr});
    board.footprints[0].neighbours.push_back({"PCB4", "gone.ctrlboard", nullptr});

    // Written and read: the places, the one taken and the files, not the pictures.
    ctrleda::io::saveBoard(board, (work / "main.ctrlboard").string());
    Board again = ctrleda::io::loadBoard((work / "main.ctrlboard").string());
    REQUIRE(again.footprints[0].places == board.footprints[0].places);
    REQUIRE(again.footprints[0].neighbours.size() == 3);
    REQUIRE(ctrleda::io::readNeighbours(again, work.string()) == std::vector<std::string>{"gone.ctrlboard"});
    REQUIRE(again.footprints[0].neighbours[0].mesh);
    // Where they are seen: the upper one 32.7 mm above this one, the other standing at the left end.
    const auto room = [&](std::size_t n) {
        const EnclosureNeighbour& other = again.footprints[0].neighbours[n];
        const auto place = std::find_if(box.places.begin(), box.places.end(), [&](const EnclosurePlace& p) { return p.name == other.place; });
        Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
        for (std::size_t i = 0; i + 2 < other.mesh->vertices.size(); i += 3) {
            const Vec3 p = neighbourPoint(again, again.footprints[0], *place, {other.mesh->vertices[i], other.mesh->vertices[i + 1], other.mesh->vertices[i + 2]});
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
        return std::pair{low, high};
    };
    const double top = toMm(again.thickness);
    REQUIRE(std::abs(room(0).second.z - (top + 32.7)) < 0.001);
    REQUIRE(std::abs(room(0).second.x - room(0).first.x - 101.4) < 0.001);
    REQUIRE(std::abs(room(1).second.x - (-53.5 + 3.6)) < 0.001);
    REQUIRE(std::abs(room(1).second.z - room(1).first.z - 34.3) < 0.001);
    REQUIRE(std::abs(room(1).second.y - room(1).first.y - 58.2) < 0.001);

    // The enclosure is bought once: the board at the first place has it in its bill of materials.
    REQUIRE(ctrleda::io::bomCsv(again).find("449-360-50") != std::string::npos);
    REQUIRE(ctrleda::io::bomCsv(upper).find("449-360-50") == std::string::npos);

    // A part 30 mm high is clear of the board above it, one of 38 mm runs into it.
    const auto tall = [](float height) {
        Mesh3 mesh;
        for (const auto& [ax, ay, bx, by] : {std::array<float, 4>{-4, -4, 4, -4}, {4, -4, 4, 4}, {4, 4, -4, 4}, {-4, 4, -4, -4}}) {
            for (float v : {ax, ay, 0.f, bx, by, 0.f, bx, by, height, ax, ay, 0.f, bx, by, height, ax, ay, height}) mesh.vertices.push_back(v);
        }
        mesh.colours.assign(mesh.vertices.size() / 9, 0x202020);
        return finishMesh(mesh);
    };
    Footprint part = basicFootprints().at("R_0603");
    part.reference = "C1", part.position = {0, 0};
    part.model = tall(30);
    again.footprints.push_back(part);
    REQUIRE(findCollisions(again).empty());
    again.footprints.back().model = tall(38);
    const auto hits = findCollisions(again);
    REQUIRE(hits.size() == 1);
    REQUIRE((hits[0].first + hits[0].second).find("PCB3 upper (upper.ctrlboard)") != std::string::npos);
    // Moved to the place of a neighbour, that one goes; the shape of the board follows.
    REQUIRE(takePlace(again, 0, 3));
    REQUIRE(again.footprints[0].neighbours.size() == 2);
    REQUIRE(toMm(outlineSize(again.outline).height()) == 56.6);
    std::filesystem::remove_all(work);
}

TEST_CASE("An enclosure brings its connectors to the board and to the schematic") {
    mcp::Session session;
    Footprint plug = basicFootprints().at("R_0603");
    plug.name = "Plug_2", plug.reference.clear();
    session.library["Plug_2"] = plug;
    SymbolDef symbol = basicSymbols().at("R");
    symbol.name = "Plug", symbol.prefix = "J", symbol.footprint = "Plug_2";
    session.symbols["Plug"] = symbol;
    // A box for two boards; the first has two plugs, the second one of them on the back.
    Footprint box;
    box.name = "Box", box.fields["category"] = "Enclosures";
    for (int n = 0; n < 2; ++n) {
        EnclosurePlace place;
        place.name = "PCB" + std::to_string(n + 1);
        const Coord w = fromMm(20 + 10 * n), h = fromMm(15);
        place.rings.push_back({{-w, -h}, {w, -h}, {w, h}, {-w, h}});
        if (n == 0) place.thickness = fromMm(1);
        place.fittings.push_back({"Plug_2", "J1", "Supply", {fromMm(-10), fromMm(5)}, 90, n == 0 ? Side::Front : Side::Back});
        if (n == 0) place.fittings.push_back({"Plug_2", "J2", "", {fromMm(10), fromMm(5)}, 0, Side::Front});
        if (n == 1) place.fittings.push_back({"Nowhere", "J9", "", {0, 0}, 0, Side::Front});
        box.places.push_back(place);
    }
    session.library["Box"] = box;
    // Turned by 90 degrees, with a part J2 of the user's there already.
    Board& board = session.board;
    Footprint own = basicFootprints().at("R_0603");
    own.reference = "J2", own.position = {fromMm(1), fromMm(1)};
    board.footprints.push_back(own);
    box.reference = "MP1", box.rotation = 90;
    board.footprints.push_back(box);
    REQUIRE(takePlace(board, 1, 0));
    FittingsReport report = session.putFittings(board);
    REQUIRE(report.added == std::vector<std::string>{"J1", "J3"});
    REQUIRE(board.thickness == fromMm(1));
    REQUIRE(report.missing.empty());
    const Footprint& first = board.footprints[static_cast<std::size_t>(board.findFootprint("J1"))];
    REQUIRE(first.position == Point{fromMm(-5), fromMm(-10)});
    REQUIRE(first.rotation == 180);
    REQUIRE((first.locked && first.fitted && first.value == "Supply"));
    REQUIRE(board.schematic.symbols.size() == 2);
    REQUIRE(board.schematic.findSymbol("J1") >= 0);
    // Written and read as they are.
    const Board again = ctrleda::io::readBoard(ctrleda::io::writeBoard(board));
    REQUIRE(again.footprints[1].places == board.footprints[1].places);
    REQUIRE(again.footprints[static_cast<std::size_t>(again.findFootprint("J1"))].fitted);
    // Once more changes nothing.
    report = session.putFittings(board);
    REQUIRE((report.added.empty() && report.removed.empty()));
    // Another place: J1 goes over to it, J3 is wired and stays as a part of its own; one is in no library.
    board.footprints[static_cast<std::size_t>(board.findFootprint("J3"))].pads[0].net = board.addNet("GND");
    REQUIRE(takePlace(board, 1, 1));
    report = session.putFittings(board);
    REQUIRE((report.added.empty() && report.removed.empty()));
    REQUIRE(report.missing == std::vector<std::string>{"Nowhere"});
    REQUIRE(board.footprints[static_cast<std::size_t>(board.findFootprint("J1"))].side == Side::Back);
    const Footprint& freed = board.footprints[static_cast<std::size_t>(board.findFootprint("J3"))];
    REQUIRE((!freed.fitted && !freed.locked));

    // Kept as an enclosure of the library: the same parts at the same places, whatever way the box lay.
    session.keepEnclosure(1, {board.findFootprint("J1"), board.findFootprint("J3")}, "Box_plugs");
    const Footprint& kept = session.library.at("Box_plugs");
    REQUIRE(session.ownFootprints.count("Box_plugs"));
    REQUIRE((kept.rotation == 0 && kept.reference.empty()));
    REQUIRE(kept.places[0].fittings == box.places[0].fittings);
    REQUIRE(kept.places[1].fittings.size() == 2);
    REQUIRE(kept.places[1].fittings[0] == box.places[1].fittings[0]);
    REQUIRE(kept.places[1].fittings[1].at == box.places[0].fittings[1].at);
    // Placed by an agent it comes with them.
    mcp::Server server(session);
    session.board = Board();
    const json placed = call(server, "footprint_place", {{"reference", "MP1"}, {"footprint", "Box"}, {"x", 0}, {"y", 0}});
    REQUIRE(placed["fittings_added"].size() == 2);
    call(server, "footprint_place", {{"reference", "MP2"}, {"footprint", "Box"}, {"x", 0}, {"y", 0}}, true);
    const json moved = call(server, "enclosure_boards", {{"take", "PCB2"}, {"save_as", "Mine"}, {"parts", {"J1"}}});
    REQUIRE(moved["fittings_removed"] == json::array({"J2"}));
    REQUIRE(moved["places"][0]["fittings"].size() == 2);
    REQUIRE(session.board.schematic.symbols.size() == 1);
    REQUIRE(session.library.at("Mine").places[1].fittings.size() == 1);
}

TEST_CASE("The places of an enclosure are taken and filled by the MCP server") {
    if (!std::filesystem::exists(CTRLEDA_TEST_DATA "/../../libraries/Enclosures/packs")) SKIP("the enclosures are not here");
    mcp::Session session;
    mcp::Server server(session);
    const std::filesystem::path work = std::filesystem::temp_directory_path() / "ctrleda-enclosure-mcp";
    std::filesystem::remove_all(work);
    std::filesystem::create_directories(work);
    call(server, "enclosure_boards", json::object(), true);   // in none
    call(server, "library_open", {{"path", CTRLEDA_TEST_DATA "/../../libraries/Enclosures/packs/apra_Rail_DB/apra_Rail_DB.ctrllib"}});
    call(server, "footprint_place", {{"reference", "MP1"}, {"footprint", "apra_449-340-40"}, {"x", 50}, {"y", 50}});
    const json told = call(server, "enclosure_boards", json::object());
    REQUIRE(told["places"].size() == 10);
    REQUIRE(told["places"][0]["board"] == "this board");
    REQUIRE(told["places"][0]["largest_board"][0] == 67.0);
    call(server, "enclosure_boards", {{"take", "PCB2"}});
    REQUIRE(toMm(outlineSize(session.board.outline).width()) == 66.4);
    call(server, "enclosure_boards", {{"take", "PCB9"}}, true);
    call(server, "enclosure_boards", {{"place", "PCB2"}, {"file", "x.ctrlboard"}}, true);
    const json made = call(server, "enclosure_boards", {{"place", "PCB4"}, {"file", "front.ctrlboard"}, {"create", true}, {"this_file", "main.ctrlboard"}, {"folder", work.string()}});
    REQUIRE_FALSE(made.contains("cannot_be_read"));
    REQUIRE(made["places"][4]["board"] == "front.ctrlboard");
    REQUIRE(ctrleda::io::loadBoard((work / "front.ctrlboard").string()).footprints[0].neighbours[0].file == "main.ctrlboard");
    const json emptied = call(server, "enclosure_boards", {{"place", "PCB4"}, {"file", ""}});
    REQUIRE_FALSE(emptied["places"][4].contains("board"));
    std::filesystem::remove_all(work);
}

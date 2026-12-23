// The currents in the copper and the heat of the board, against sums done by hand.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Calc.h"
#include "ctrlboard/core/PowerFlow.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/PowerMap.h"
#include "ctrlboard/mcp/Server.h"
#include "ctrlboard/mcp/Session.h"

#include <nlohmann/json.hpp>

using namespace ctrlboard;
using namespace ctrlboard::core;

namespace {

constexpr double kRho = 1.724e-5;   // ohm mm at 20 degrees

bool near(double a, double b, double share) { return std::abs(a - b) <= share * std::abs(b); }

Footprint onePad(const std::string& reference, double x, double y, double w, double h, int net, bool through = false) {
    Footprint footprint;
    footprint.reference = reference;
    footprint.position = {fromMm(x), fromMm(y)};
    Pad pad;
    pad.name = "1";
    pad.width = fromMm(w), pad.height = fromMm(h);
    pad.net = net;
    if (through) pad.type = PadType::ThroughHole, pad.drill = fromMm(0.8), pad.shape = PadShape::Circle;
    footprint.pads.push_back(pad);
    return footprint;
}

Track track(int net, int layer, double x0, double y0, double x1, double y1, double width) {
    Track t;
    t.net = net, t.layer = layer, t.a = {fromMm(x0), fromMm(y0)}, t.b = {fromMm(x1), fromMm(y1)}, t.width = fromMm(width);
    return t;
}

double dropOf(const NetFlow& flow, const std::string& at) {
    for (const NetFlow::Port& port : flow.ports) if (port.at == at) return flow.nominal - port.volts;
    return std::nan("");
}
double currentOf(const NetFlow& flow, const std::string& at) {
    for (const NetFlow::Port& port : flow.ports) if (port.at == at) return port.amperes;
    return std::nan("");
}

Board empty() {
    Board board;
    board.setRectangularOutline(fromMm(120), fromMm(60));
    board.addNet("VCC");
    board.addNet("GND");
    return board;
}

}  // namespace

TEST_CASE("The drop along a track is length by width by thickness") {
    Board board = empty();
    const int vcc = board.findNet("VCC");
    board.footprints = {onePad("J1", 10, 10, 1, 1, vcc), onePad("U1", 111, 10, 1, 1, vcc)};
    board.tracks = {track(vcc, 0, 10, 10, 60, 10, 1), track(vcc, 0, 60, 10, 111, 10, 1)};
    const NetFlow flow = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 2, false, 0}});
    // Between the edges of the pads: 100 mm.
    REQUIRE(near(dropOf(flow, "U1"), 2 * kRho * 100 / (1 * 0.035), 0.005));
    REQUIRE(near(currentOf(flow, "J1"), -2, 1e-6));
    REQUIRE(near(flow.watts, 2 * dropOf(flow, "U1"), 1e-6));
    REQUIRE(flow.unreached.empty());
    REQUIRE(flow.pieces.size() == 2);
    REQUIRE(near(flow.pieces[0].density, 2 / 0.035, 1e-6));
    REQUIRE(near(flow.pieces[0].rise, std::pow(2 / calc::trackCurrent(1, 1, 0.035, true), 1 / 0.44), 1e-6));

    // Warm copper resists more.
    FlowOptions warm;
    warm.temperature = [](Vec2, int) { return 120.0; };
    REQUIRE(near(dropOf(solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 2, false, 0}}, warm), "U1") / dropOf(flow, "U1"), 1.393, 0.001));

    // Cut through: not joined.
    board.tracks.pop_back();
    const NetFlow cut = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 2, false, 0}, {"X9", 1, false, 0}});
    REQUIRE(cut.unreached == std::vector<std::string>{"U1"});
    REQUIRE(cut.unknown == std::vector<std::string>{"X9"});
}

TEST_CASE("Tracks that split, meet in the middle, cross and bend") {
    Board board = empty();
    const int vcc = board.findNet("VCC");
    // Two ways of the same length, one twice as wide: a third and two thirds of the current.
    board.footprints = {onePad("J1", 10, 10, 1, 1, vcc), onePad("U1", 50, 10, 1, 1, vcc)};
    board.tracks = {track(vcc, 0, 10, 10, 10, 20, 1), track(vcc, 0, 10, 20, 50, 20, 1), track(vcc, 0, 50, 20, 50, 10, 1),
                    track(vcc, 0, 10, 10, 10, 0.5, 2), track(vcc, 0, 10, 0.5, 50, 0.5, 2), track(vcc, 0, 50, 0.5, 50, 10, 2)};
    NetFlow flow = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 3, false, 0}});
    double narrow = 0, wide = 0;
    for (const NetFlow::Piece& piece : flow.pieces) {
        if (piece.track == 1) narrow = std::max(narrow, piece.amperes);
        if (piece.track == 4) wide = std::max(wide, piece.amperes);
    }
    REQUIRE(near(narrow + wide, 3, 1e-3));
    REQUIRE(near(wide / narrow, 2, 0.03));

    // A track that ends in the middle of another one takes its share from there.
    board.footprints.push_back(onePad("U2", 30, 40, 1, 1, vcc));
    board.tracks = {track(vcc, 0, 10, 10, 50, 10, 1), track(vcc, 0, 30, 40, 30, 10, 0.5)};
    flow = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 1, false, 0}, {"U2", 1, false, 0}});
    REQUIRE(near(dropOf(flow, "U1"), kRho / 0.035 * (2 * 19.5 + 19.5), 0.01));
    REQUIRE(near(dropOf(flow, "U2"), kRho / 0.035 * (2 * 19.5 + 29.5 / 0.5), 0.01));
    // The same crossing it instead of ending on it.
    board.tracks[1] = track(vcc, 0, 30, 40, 30, 5, 0.5);
    flow = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 1, false, 0}, {"U2", 1, false, 0}});
    REQUIRE(near(dropOf(flow, "U2"), kRho / 0.035 * (2 * 19.5 + 29.5 / 0.5), 0.01));
    // On another layer it does not meet it.
    board.tracks[1].layer = 1;
    REQUIRE(solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 1, false, 0}, {"U2", 1, false, 0}}).unreached.size() == 1);

    // A half circle is longer than its line.
    Track arc = track(vcc, 0, 10, 10, 50, 10, 1);
    arc.bow = fromMm(20);
    board.tracks = {arc};
    flow = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 1, false, 0}});
    REQUIRE(near(dropOf(flow, "U1"), kRho / 0.035 * (3.14159265 * 20 - 1), 0.02));
}

TEST_CASE("Vias carry the current by the copper on their walls") {
    Board board = empty();
    const int vcc = board.findNet("VCC");
    board.footprints = {onePad("J1", 10, 10, 1, 1, vcc), onePad("U1", 50, 10, 1, 1, vcc)};
    board.footprints[1].side = Side::Back;
    board.tracks = {track(vcc, 0, 10, 10, 30, 10, 1), track(vcc, 1, 30, 10, 50, 10, 1)};
    Via via;
    via.net = vcc, via.position = {fromMm(30), fromMm(10)}, via.diameter = fromMm(0.6), via.drill = fromMm(0.3);
    board.vias = {via};
    const NetFlow flow = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 1, false, 0}});
    REQUIRE(flow.vias.size() == 1);
    REQUIRE(near(flow.vias[0].amperes, 1, 1e-6));
    const double wall = 3.14159265 * 0.32 * 0.02, tall = 1.6 - 0.035;
    REQUIRE(near(dropOf(flow, "U1"), kRho * (2 * 19.2 / 0.035 + tall / wall), 0.01));
}

TEST_CASE("A pour is a sheet: a strip of it has its length by its width") {
    Board board = empty();
    const int vcc = board.findNet("VCC");
    // 80 by 20 mm between two bars as wide as it.
    board.footprints = {onePad("J1", 10, 30, 1, 20, vcc), onePad("U1", 90, 30, 1, 20, vcc)};
    Zone zone;
    zone.net = vcc, zone.layer = 0, zone.solid = true;
    zone.outline = rectangleOutline({fromMm(9.5), fromMm(20)}, {fromMm(90.5), fromMm(40)});
    board.zones = {zone};
    fillZones(board);
    const double exact = 10 * kRho * 79 / (20 * 0.035);
    for (const int cells : {4000, 20000, 120000}) {
        FlowOptions options;
        options.mostCells = cells;
        const NetFlow flow = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"U1", 10, false, 0}}, options);
        INFO(cells << " " << dropOf(flow, "U1") << " " << exact);
        REQUIRE(near(dropOf(flow, "U1"), exact, 0.02));
        REQUIRE(near(flow.watts, 10 * dropOf(flow, "U1"), 1e-4));
        REQUIRE(flow.sheets.size() == 1);
        // In the middle the current is even.
        const NetFlow::Sheet& sheet = flow.sheets[0];
        const float middle = sheet.density[sheet.at(sheet.columns / 2, sheet.rows / 2)];
        REQUIRE(near(middle, 10 / (20 * 0.035), 0.03));
    }
    // Turned by 45 degrees it is still the same strip.
    Board turned = empty();
    turned.setRectangularOutline(fromMm(120), fromMm(120));
    const double c = std::sqrt(0.5);
    const auto spin = [&](double x, double y) { return Point{fromMm(20 + x * c - y * c), fromMm(20 + x * c + y * c)}; };
    turned.footprints = {onePad("J1", 0, 0, 1, 20, vcc), onePad("U1", 0, 0, 1, 20, vcc)};
    turned.footprints[0].position = spin(10, 0), turned.footprints[1].position = spin(90, 0);
    turned.footprints[0].rotation = turned.footprints[1].rotation = 45;
    zone.outline = {spin(9.5, -10), spin(90.5, -10), spin(90.5, 10), spin(9.5, 10)};
    turned.zones = {zone};
    fillZones(turned);
    const NetFlow flow = solveNet(turned, "VCC", {{"J1", 0, true, 5}, {"U1", 10, false, 0}});
    INFO(dropOf(flow, "U1") << " " << exact);
    REQUIRE(near(dropOf(flow, "U1"), exact, 0.03));

    // A track that runs into the pour and out of it again.
    Board mixed = empty();
    mixed.footprints = {onePad("J1", 10, 30, 1, 1, vcc), onePad("U1", 110, 30, 1, 1, vcc)};
    zone.outline = rectangleOutline({fromMm(40), fromMm(20)}, {fromMm(80), fromMm(40)});
    mixed.zones = {zone};
    mixed.tracks = {track(vcc, 0, 10, 30, 110, 30, 1)};
    fillZones(mixed);
    const NetFlow through = solveNet(mixed, "VCC", {{"J1", 0, true, 5}, {"U1", 1, false, 0}});
    const double tracks = kRho / 0.035 * (29.5 + 29.5);
    REQUIRE(dropOf(through, "U1") > tracks * 1.01);
    REQUIRE(dropOf(through, "U1") < tracks + kRho / 0.035 * 5);   // the sheet is a few squares, not forty
}

TEST_CASE("The pads of a part share the current by what leads to them") {
    Board board = empty();
    const int vcc = board.findNet("VCC");
    Footprint chip = onePad("U1", 60, 10, 1, 1, vcc);
    Pad second = chip.pads[0];
    second.name = "2", second.offset = {0, fromMm(20)};
    chip.pads.push_back(second);
    board.footprints = {onePad("J1", 10, 10, 1, 1, vcc), onePad("J2", 10, 30, 1, 1, vcc), chip};
    board.tracks = {track(vcc, 0, 10, 10, 60, 10, 1), track(vcc, 0, 10, 30, 60, 30, 3)};
    const NetFlow flow = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"J2", 0, true, 5}, {"U1", 4, false, 0}});
    REQUIRE(near(currentOf(flow, "J1"), -1, 0.01));
    REQUIRE(near(currentOf(flow, "J2"), -3, 0.01));
    // One pad named: only by it.
    const NetFlow one = solveNet(board, "VCC", {{"J1", 0, true, 5}, {"J2", 0, true, 5}, {"U1.1", 4, false, 0}});
    REQUIRE(near(currentOf(one, "J1"), -4, 0.01));
}

TEST_CASE("The heat of a board goes to the air, all of it") {
    Board board = empty();
    board.setRectangularOutline(fromMm(100), fromMm(100));
    // Spread evenly on copper on both sides: every place as warm as every other.
    Zone zone;
    zone.solid = true, zone.net = board.findNet("GND");
    zone.outline = board.outline;
    board.zones = {zone, zone};
    board.zones[1].layer = 1;
    fillZones(board);
    std::vector<HeatSource> even;
    for (int x = 0; x < 100; x += 2) for (int y = 0; y < 100; y += 2) even.push_back({{(x + 1) * 1e6, (y + 1) * 1e6}, 0, 2.0 / 2500});
    const BoardHeat flat = solveHeat(board, even, {});
    REQUIRE(near(flat.watts, 2, 1e-9));
    REQUIRE(near(flat.toAir, 2, 0.01));
    const double middle = flat.celsiusAt({50e6, 50e6}, 0), corner = flat.celsiusAt({3e6, 3e6}, 0);
    REQUIRE(std::abs(middle - corner) < 0.5);
    // 2 W over 2 x 100 cm2 with about 10 W/m2K: some ten degrees.
    REQUIRE(middle - 25 > 7);
    REQUIRE(middle - 25 < 13);

    // From one spot: warmer there; without copper much warmer; wind cools.
    const std::vector<HeatSource> spot = {{{50e6, 50e6}, 0, 1}};
    const BoardHeat copper = solveHeat(board, spot, {});
    REQUIRE(near(copper.toAir, 1, 0.01));
    REQUIRE(std::hypot(toMm(copper.hottestAt.x) - 50, toMm(copper.hottestAt.y) - 50) < 2);
    Board bare = board;
    bare.zones.clear();
    const BoardHeat naked = solveHeat(bare, spot, {});
    REQUIRE(naked.hottest - 25 > 3 * (copper.hottest - 25));
    REQUIRE(near(naked.toAir, 1, 0.01));
    REQUIRE(solveHeat(board, spot, {25, 2}).hottest < copper.hottest - 1);
    REQUIRE(near(solveHeat(board, spot, {60, 0}).hottest - 60, copper.hottest - 25, 0.25));
    // Nothing goes over an opening, and nothing is told where there is no board.
    Board slotted = board;
    slotted.cutouts = {rectangleOutline({fromMm(60), 0}, {fromMm(64), fromMm(100)})};
    slotted.cutouts[0][0].y -= fromMm(1), slotted.cutouts[0][1].y -= fromMm(1), slotted.cutouts[0][2].y += fromMm(1), slotted.cutouts[0][3].y += fromMm(1);
    const BoardHeat split = solveHeat(slotted, spot, {});
    REQUIRE(split.celsiusAt({90e6, 50e6}, 0) < 25.1);
    REQUIRE(split.celsiusAt({40e6, 50e6}, 0) > copper.celsiusAt({40e6, 50e6}, 0));
}

TEST_CASE("The heat of a part takes the easy way: the pad on the copper") {
    Board board = empty();
    Footprint chip = onePad("U1", 60, 30, 3, 3, board.findNet("GND"));
    Pad leg = chip.pads[0];
    leg.name = "2", leg.net = 0, leg.offset = {fromMm(5), 0};
    chip.pads.push_back(leg);
    board.footprints = {chip};
    Zone zone;
    zone.solid = true, zone.net = board.findNet("GND");
    zone.outline = rectangleOutline({0, 0}, {fromMm(62.5), fromMm(60)});
    board.zones = {zone};
    fillZones(board);
    board.partHeat["U1"] = {1, 0, 0};
    const PowerReport report = analysePower(board);
    REQUIRE(near(report.heat.toAir, 1, 0.01));
    // Evenly shared, the leg without copper would be far hotter than the pad.
    const double pad = report.heat.celsiusAt({60e6, 30e6}, 0), alone = report.heat.celsiusAt({65e6, 30e6}, 0);
    const BoardHeat even = solveHeat(board, {{{60e6, 30e6}, 0, 0.5}, {{65e6, 30e6}, 0, 0.5}}, {});
    REQUIRE(alone - pad < 0.5 * (even.celsiusAt({65e6, 30e6}, 0) - even.celsiusAt({60e6, 30e6}, 0)));
}

TEST_CASE("Heat runs along copper as a fin") {
    // A strip 100 x 5 mm, copper on both sides, heated at one end, in a wind that makes the film nearly constant:
    // T(x) = T0 cosh(m (L - x)) / cosh(m L), m^2 = perimeter film / (k section).
    Board board = empty();
    board.setRectangularOutline(fromMm(100), fromMm(5));
    Zone zone;
    zone.solid = true, zone.net = board.findNet("GND"), zone.outline = board.outline;
    board.zones = {zone, zone};
    board.zones[1].layer = 1;
    fillZones(board);
    std::vector<HeatSource> end;
    for (int layer = 0; layer < 2; ++layer) for (int k = 0; k < 10; ++k) end.push_back({{0.25e6, (0.25 + 0.5 * k) * 1e6}, layer, 0.01 / 20});
    const BoardHeat heat = solveHeat(board, end, {25, 3});
    const double t0 = heat.celsiusAt({0.25e6, 2.5e6}, 0) - 25, tx = heat.celsiusAt({30.25e6, 2.5e6}, 0) - 25;
    // The film from the balance: all heat leaves the faces.
    double sum = 0;
    int squares = 0;
    for (int c = 0; c < heat.columns; ++c) for (int r = 0; r < heat.rows; ++r) sum += heat.at(c, r, 0) - 25, ++squares;
    const double film = 0.01 / (2 * 500 * sum / squares);   // W/mm2K
    const double section = 2 * 0.035 * 0.39 + 1.53 * 0.0008;   // k times thickness
    const double m = std::sqrt(2 * film / section);
    INFO(t0 << " " << tx << " film " << film * 1e6 << " m " << m);
    REQUIRE(near(tx / t0, std::cosh(m * 70) / std::cosh(m * 100), 0.03));
}

TEST_CASE("The whole board: rails with a regulator between them, the way back, findings") {
    Board board = empty();
    const int gnd = board.findNet("GND"), in = board.addNet("+12V"), out = board.addNet("+3V3");
    const auto part = [&](const std::string& reference, double x, std::vector<int> nets) {
        Footprint footprint;
        footprint.reference = reference;
        footprint.position = {fromMm(x), fromMm(30)};
        for (std::size_t i = 0; i < nets.size(); ++i) {
            Pad pad;
            pad.name = std::to_string(i + 1), pad.width = pad.height = fromMm(1.5), pad.net = nets[i], pad.offset = {0, fromMm(5.0 * static_cast<double>(i))};
            footprint.pads.push_back(pad);
        }
        return footprint;
    };
    board.footprints = {part("J1", 10, {in, gnd}), part("U1", 40, {in, gnd, out}), part("U2", 100, {out, gnd})};
    board.tracks = {track(in, 0, 10, 30, 40, 30, 1), track(gnd, 0, 10, 35, 40, 35, 1), track(gnd, 0, 40, 35, 100, 35, 1), track(out, 0, 40, 40, 100, 30, 0.15)};
    PowerRail supply{"+12V", 12, "GND", {"J1"}, {{"U1", 0.4}}}, logic{"+3V3", 3.3, "GND", {"U1"}, {{"U2", 1}}};
    board.rails = {supply, logic};
    const std::map<std::string, double> watts = wattsByRails(board);
    REQUIRE(near(watts.at("U1"), 12 * 0.4 - 3.3, 1e-9));
    REQUIRE(near(watts.at("U2"), 3.3, 1e-9));
    REQUIRE_FALSE(watts.count("J1"));

    PowerReport report = analysePower(board);
    REQUIRE(report.flows.size() == 3);
    const NetFlow& back = report.flows[2];
    REQUIRE(back.net == "GND");
    // From U1 to J1 flows what J1 gives; from U2 to U1 what U2 takes.
    for (const NetFlow::Piece& piece : back.pieces) REQUIRE(near(piece.amperes, piece.track == 1 ? 0.4 : 1.0, 1e-3));
    REQUIRE(report.loads.size() == 2);
    const PowerReport::Load& last = report.loads[1];
    REQUIRE(last.at == "U2");
    REQUIRE(last.dropSupply > 0.1);
    REQUIRE(last.dropReturn > 0.02);
    REQUIRE(near(last.volts, 3.3 - last.dropSupply - last.dropReturn, 1e-9));
    // Its supply is too thin, and too much is lost.
    const auto has = [&](PowerFinding::Kind kind, const std::string& where) {
        return std::any_of(report.findings.begin(), report.findings.end(), [&](const PowerFinding& f) { return f.kind == kind && f.where == where; });
    };
    REQUIRE(has(PowerFinding::Kind::Drop, "U2"));
    REQUIRE(has(PowerFinding::Kind::Track, "track 3"));
    REQUIRE_FALSE(has(PowerFinding::Kind::Track, "track 0"));
    REQUIRE(report.heat.hottest > 60);
    REQUIRE(report.parts.size() == 2);
    REQUIRE(near(report.heat.watts, report.copperWatts + 1.5 + 3.3, 0.02));

    // The chip above the board, given by hand, and its limit.
    board.partHeat["U2"] = {2, 20, 100};
    report = analysePower(board);
    const auto chip = std::find_if(report.parts.begin(), report.parts.end(), [](const PowerReport::Part& p) { return p.reference == "U2"; });
    REQUIRE(chip->given);
    REQUIRE(near(chip->junction - chip->board, 40, 1e-9));
    REQUIRE(has(PowerFinding::Kind::Hot, "U2"));

    // It is kept in the file.
    const Board again = io::readBoard(io::writeBoard(board));
    REQUIRE(again.rails == board.rails);
    REQUIRE(again.partHeat == board.partHeat);
    // A rail without a source, a load that is none of its pads.
    board.rails = {{"+3V3", 3.3, "GND", {}, {{"U2", 1}, {"J1", 1}}}};
    report = analysePower(board);
    REQUIRE(has(PowerFinding::Kind::NoSource, "+3V3"));
    REQUIRE(has(PowerFinding::Kind::Unreached, "U2"));
    REQUIRE(has(PowerFinding::Kind::Unknown, "J1"));
    REQUIRE(analysePower(Board{}).flows.empty());
}

TEST_CASE("The current of an inductor comes from the regulator behind it, and goes back to it") {
    Board board = empty();
    const int gnd = board.findNet("GND"), in = board.addNet("+12V"), sw = board.addNet("SW"), out = board.addNet("+5V");
    const auto part = [&](const std::string& reference, double x, std::vector<int> nets) {
        Footprint footprint = onePad(reference, x, 30, 1.5, 1.5, nets[0]);
        for (std::size_t i = 1; i < nets.size(); ++i) {
            Pad pad = footprint.pads[0];
            pad.name = std::to_string(i + 1), pad.net = nets[i], pad.offset = {0, fromMm(5.0 * static_cast<double>(i))};
            footprint.pads.push_back(pad);
        }
        return footprint;
    };
    board.footprints = {part("J1", 10, {in, gnd}), part("U1", 40, {in, gnd, sw}), part("L1", 60, {out, sw}), part("U2", 100, {out, gnd})};
    board.tracks = {track(in, 0, 10, 30, 40, 30, 1), track(gnd, 0, 10, 35, 100, 35, 1), track(sw, 0, 40, 40, 60, 35, 1), track(out, 0, 60, 30, 100, 30, 1)};
    board.tracks[2].layer = 1;
    board.rails = {{"+12V", 12, "GND", {"J1"}, {{"U1", 0.5}}}, {"+5V", 5, "GND", {"L1"}, {{"U2", 1}}}};
    REQUIRE(near(wattsByRails(board).at("U1"), 1, 1e-9));
    const PowerReport report = analysePower(board);
    REQUIRE(report.flows.size() == 3);
    for (const NetFlow::Piece& piece : report.flows[2].pieces) REQUIRE(near(piece.amperes, piece.a.x < fromMm(40) && piece.b.x <= fromMm(41) ? 0.5 : 1.0, 1e-3));
    REQUIRE(report.loads[1].dropReturn > 0.02);
    REQUIRE(std::none_of(report.findings.begin(), report.findings.end(), [](const PowerFinding& f) { return f.kind == PowerFinding::Kind::NoReturn; }));
}

TEST_CASE("The voltage a net name tells") {
    const std::vector<std::pair<std::string, double>> names = {{"+3V3", 3.3}, {"3.3V", 3.3}, {"+5V", 5}, {"5V_USB", 5}, {"/power/+12V", 12}, {"VBUS", 5}, {"1V8", 1.8}, {"+1V05", 1.05},
                                                              {"V3P3V", 3.3}, {"VCC3V3", 3.3}, {"VDD_1V2", 0}, {"+24V", 24}, {"GPIO5", 0}, {"SDA1", 0}, {"-12V", 0}, {"GND", 0}, {"VCC", 0}, {"R12", 0}};
    for (const auto& [name, volts] : names) {
        INFO(name);
        if (name == "VDD_1V2") REQUIRE(voltageOfName(name) == 1.2);
        else REQUIRE(std::abs(voltageOfName(name) - volts) < 1e-9);
    }
}

TEST_CASE("Supplies are found by their names, and worked out over MCP", "[mcp]") {
    mcp::Session session;
    mcp::Server server(session);
    Board& board = session.board;
    board = empty();
    const int gnd = board.findNet("GND"), in = board.addNet("+12V"), out = board.addNet("+3V3");
    const auto part = [&](const std::string& reference, double x, std::vector<int> nets) {
        Footprint footprint = onePad(reference, x, 30, 1.5, 1.5, nets[0]);
        for (std::size_t i = 1; i < nets.size(); ++i) {
            Pad pad = footprint.pads[0];
            pad.name = std::to_string(i + 1), pad.net = nets[i], pad.offset = {0, fromMm(5.0 * static_cast<double>(i))};
            footprint.pads.push_back(pad);
        }
        return footprint;
    };
    board.footprints = {part("J1", 10, {in, gnd}), part("U1", 40, {in, gnd, out}), part("U2", 100, {out, gnd}), part("C1", 90, {out, gnd})};
    board.tracks = {track(in, 0, 10, 30, 40, 30, 1), track(gnd, 0, 10, 35, 100, 35, 1), track(out, 0, 40, 40, 100, 30, 0.15)};
    const auto call = [&](const std::string& tool, const nlohmann::json& args, bool error = false) {
        const nlohmann::json request = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", tool}, {"arguments", args}}}};
        const nlohmann::json answer = nlohmann::json::parse(server.handleMessage(request.dump()));
        INFO(answer.dump().substr(0, 2000));
        REQUIRE(answer.contains("result"));
        REQUIRE(answer["result"]["isError"].get<bool>() == error);
        return answer["result"];
    };
    call("power_analyse", nlohmann::json::object(), true);
    const nlohmann::json guessed = call("power_rail_list", nlohmann::json::object())["structuredContent"]["guessed"];
    REQUIRE(guessed.size() == 2);
    REQUIRE(guessed[0]["net"] == "+12V");
    REQUIRE(guessed[0]["sources"][0] == "J1");
    REQUIRE(guessed[0]["loads"][0]["at"] == "U1");
    REQUIRE(guessed[1]["sources"][0] == "U1");
    REQUIRE(guessed[1]["return"] == "GND");
    REQUIRE(guessed[1]["loads"].size() == 1);
    call("power_rail_set", {{"net", "+12V"}, {"sources", {"J1"}}, {"loads", {{{"at", "U1"}, {"amperes", 0.4}}}}});
    call("power_rail_set", {{"net", "+3V3"}, {"sources", {"U1"}}, {"loads", {{{"at", "U2"}, {"amperes", 1}}}}});
    call("power_rail_set", {{"net", "+9V"}}, true);
    call("part_heat_set", {{"reference", "U2"}, {"theta_jb", 15}, {"ambient", 40}});
    REQUIRE(session.board.partHeat.at("U2").watts == 3.3);
    const nlohmann::json result = call("power_analyse", {{"picture", "drop"}, {"width", 300}});
    const nlohmann::json& figures = result["structuredContent"];
    REQUIRE(figures["loads"].size() == 2);
    REQUIRE(figures["loads"][1]["volts"].get<double>() < 3.3);
    REQUIRE(figures["findings"].size() >= 2);
    REQUIRE(figures["scale"]["red"].get<double>() > 50);
    REQUIRE(result["content"].size() == 2);   // the text and the picture
    REQUIRE(io::powerCsv(board, analysePower(board)).find("U2,+3V3,1.000,") != std::string::npos);
    call("power_rail_set", {{"net", "+3V3"}, {"remove", true}});
    REQUIRE(session.board.rails.size() == 1);
}

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>

#include "ctrleda/drc/Drc.h"
#include "ctrleda/core/Zones.h"
#include "ctrleda/core/Calc.h"
#include "ctrleda/core/Length.h"
#include "ctrleda/io/BoardFile.h"
#include <set>
#include "ctrleda/core/Arrange.h"
#include "ctrleda/core/BasicLibrary.h"
#include "helpers.h"
#include "ctrleda/core/Schematic.h"

using namespace ctrleda::core;
using namespace ctrleda;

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

TEST_CASE("A class of nets has rules of its own") {
    REQUIRE(matchesPattern("+24V", "+24v"));
    REQUIRE(matchesPattern("GND_ISO", "GND*"));
    REQUIRE(matchesPattern("ETH_TX_P", "ETH_*_?"));
    REQUIRE_FALSE(matchesPattern("ETH_TX", "ETH_*_?"));
    REQUIRE_FALSE(matchesPattern("VIN", "V"));

    // Two tracks 0.3 mm apart, edge to edge: fine by the board rules.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int high = board.addNet("HV_BUS"), signal = board.addNet("SIG");
    board.tracks.push_back({high, 0, {fromMm(5), fromMm(10)}, {fromMm(25), fromMm(10)}, fromMm(0.25)});
    board.tracks.push_back({signal, 0, {fromMm(5), fromMm(10.55)}, {fromMm(25), fromMm(10.55)}, fromMm(0.25)});
    board.rules.severity["dangling_track"] = Severity::Ignore;
    REQUIRE(drc::check(board).clean());

    // The high voltage class asks for more, of itself and of what comes near it.
    NetClass netClass;
    netClass.name = "High voltage";
    netClass.patterns = {"HV*"};
    netClass.clearance = fromMm(0.5);
    netClass.trackWidth = fromMm(0.8);
    netClass.viaDiameter = fromMm(1.0);
    netClass.viaDrill = fromMm(0.5);
    board.rules.classes = {netClass};
    REQUIRE(board.classOf(high) == &board.rules.classes[0]);
    REQUIRE(board.classOf(signal) == nullptr);
    REQUIRE(board.clearanceBetween(high, signal) == fromMm(0.5));
    REQUIRE(board.clearanceBetween(signal, signal) == fromMm(0.2));
    REQUIRE(board.trackWidthOf(high) == fromMm(0.8));
    REQUIRE(board.trackWidthOf(signal) == fromMm(0.25));
    REQUIRE(board.viaDiameterOf(high) == fromMm(1.0));
    const drc::Report report = drc::check(board);
    REQUIRE(count(report, "clearance") == 1);
    REQUIRE(report.violations[0].requiredMm == 0.5);
    REQUIRE(report.errors() == 1);

    // The rules, the class and the weights are kept in the file.
    board.rules.minAnnularRing = fromMm(0.15);
    board.rules.severity["silk_over_pad"] = Severity::Error;
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.rules == board.rules);
}

TEST_CASE("What the manufacturer cannot drill is reported") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.rules.severity["dangling_track"] = Severity::Ignore;
    const int net = board.addNet("A");
    board.vias.push_back({net, {fromMm(5), fromMm(5)}, fromMm(0.6), fromMm(0.3)});     // fine
    REQUIRE(drc::check(board).clean());
    board.vias.push_back({net, {fromMm(10), fromMm(5)}, fromMm(0.35), fromMm(0.25)});  // too small, ring 0.05
    board.vias.push_back({net, {fromMm(5.5), fromMm(5)}, fromMm(0.6), fromMm(0.3)});   // 0.2 of wall to the first
    Footprint header = test::testPoint("J1", 20, 10, 1.0);
    header.pads[0].type = PadType::ThroughHole;
    header.pads[0].drill = fromMm(0.9);  // a ring of 0.05
    Footprint pin = test::testPoint("J2", 24, 10, 1.0);
    pin.pads[0].type = PadType::ThroughHole;
    pin.pads[0].drill = fromMm(0.15);    // too thin a drill
    board.footprints = {header, pin};
    const drc::Report report = drc::check(board);
    REQUIRE(count(report, "via_diameter") == 1);
    REQUIRE(count(report, "annular_ring") == 2);  // the small via and J1
    REQUIRE(count(report, "hole_size") == 1);
    REQUIRE(count(report, "hole_to_hole") == 1);
    REQUIRE(count(report, "via_drill") == 0);
}

TEST_CASE("An area with rules of its own has the say inside it") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    const int a = board.addNet("A"), b = board.addNet("B");
    // Two tracks 0.1 mm wide, 0.12 mm apart, twice: at the left inside the area, at the right outside it.
    for (double x : {5.0, 25.0}) {
        board.tracks.push_back({a, 0, {fromMm(x), fromMm(5)}, {fromMm(x + 8), fromMm(5)}, fromMm(0.1)});
        board.tracks.push_back({b, 0, {fromMm(x), fromMm(5.22)}, {fromMm(x + 8), fromMm(5.22)}, fromMm(0.1)});
    }
    board.rules.minTrackWidth = fromMm(0.15);
    REQUIRE(count(drc::check(board), "clearance") == 2);
    REQUIRE(count(drc::check(board), "track_width") == 4);
    board.ruleAreas.push_back({"under U1", -1, {{fromMm(4), fromMm(3)}, {fromMm(14), fromMm(3)}, {fromMm(14), fromMm(8)}, {fromMm(4), fromMm(8)}}, fromMm(0.1), fromMm(0.1)});
    REQUIRE(board.clearanceAt(a, b, {fromMm(9), fromMm(5)}, 0) == fromMm(0.1));
    REQUIRE(board.clearanceAt(a, b, {fromMm(29), fromMm(5)}, 0) == board.rules.clearance);
    REQUIRE(count(drc::check(board), "clearance") == 1);    // only the pair outside the area
    REQUIRE(count(drc::check(board), "track_width") == 2);
    // On another layer the area says nothing; the file keeps it.
    board.ruleAreas[0].layer = 1;
    REQUIRE(count(drc::check(board), "clearance") == 2);
    board.ruleAreas[0].layer = 0;
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.ruleAreas == board.ruleAreas);
    REQUIRE(count(drc::check(loaded), "clearance") == 1);
}

TEST_CASE("A strip of solder mask too thin to stay is found") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    // Two pads 0.9 mm wide, 1.1 mm from middle to middle: 0.2 mm of copper gap, 0.1 mm of mask with 0.05 mm expansion.
    Footprint part = test::chip("U1", 10, 10);
    part.pads[0].offset = {-fromMm(0.55), 0};
    part.pads[1].offset = {fromMm(0.55), 0};
    part.pads[0].width = part.pads[1].width = fromMm(0.9);
    board.footprints = {part};
    test::connect(board, "A", "U1", "1");
    test::connect(board, "B", "U1", "2");
    board.rules.clearance = fromMm(0.1);
    REQUIRE(count(drc::check(board), "mask_bridge") == 0);
    board.rules.maskExpansion = fromMm(0.075);  // openings larger: 0.05 mm of mask left
    const drc::Report report = drc::check(board);
    REQUIRE(count(report, "mask_bridge") == 1);
    REQUIRE(report.errors() == 0);  // a warning
    board.rules.maskBridge = 0;     // not checked
    REQUIRE(count(drc::check(board), "mask_bridge") == 0);
    // Pads of one net may share an opening.
    board.rules.maskBridge = fromMm(0.1);
    board.footprints[0].pads[1].net = board.footprints[0].pads[0].net;
    REQUIRE(count(drc::check(board), "mask_bridge") == 0);
}

TEST_CASE("Mask and paste openings of one part and one pad, the stencil and the bill of materials") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    Footprint part = test::chip("U1", 10, 10);
    part.pads[0].offset = {-fromMm(0.55), 0};
    part.pads[1].offset = {fromMm(0.55), 0};
    part.pads[0].width = part.pads[1].width = fromMm(0.9);
    board.footprints = {part, test::chip("R1", 20, 10), test::chip("R2", 20, 14)};
    test::connect(board, "A", "U1", "1");
    test::connect(board, "B", "U1", "2");
    board.rules.clearance = fromMm(0.1);
    REQUIRE(count(drc::check(board), "mask_bridge") == 0);

    // The part's own opening is larger than the board's: the strip between its pads gets too thin.
    board.footprints[0].maskExpansion = fromMm(0.075);
    REQUIRE(board.maskExpansionOf(board.footprints[0], board.footprints[0].pads[0]) == fromMm(0.075));
    REQUIRE(board.maskExpansionOf(board.footprints[1], board.footprints[1].pads[0]) == fromMm(0.05));
    REQUIRE(count(drc::check(board), "mask_bridge") == 1);
    // One pad says otherwise: with no expansion on it the strip is 0.125 mm again.
    board.footprints[0].pads[0].maskExpansion = 0;
    REQUIRE(count(drc::check(board), "mask_bridge") == 0);

    // Paste: the pad's value before the footprint's before the board's; a pad may have none.
    board.rules.pasteShrink = fromMm(0.02);
    board.footprints[0].pasteShrink = fromMm(0.05);
    board.footprints[0].pads[1].pasteShrink = fromMm(0.1);
    REQUIRE(board.pasteShrinkOf(board.footprints[0], board.footprints[0].pads[0]) == fromMm(0.05));
    REQUIRE(board.pasteShrinkOf(board.footprints[0], board.footprints[0].pads[1]) == fromMm(0.1));
    REQUIRE(board.pasteShrinkOf(board.footprints[1], board.footprints[1].pads[0]) == fromMm(0.02));
    REQUIRE(board.hasPaste(board.footprints[0], board.footprints[0].pads[0]));
    board.footprints[0].pads[0].noPaste = true;
    REQUIRE_FALSE(board.hasPaste(board.footprints[0], board.footprints[0].pads[0]));

    // All of it comes back from the file.
    const std::string path = (std::filesystem::temp_directory_path() / "ctrleda-openings.ctrlboard").string();
    io::saveBoard(board, path);
    const Board read = io::loadBoard(path);
    REQUIRE(read.footprints[0].maskExpansion == board.footprints[0].maskExpansion);
    REQUIRE(read.footprints[0].pasteShrink == board.footprints[0].pasteShrink);
    REQUIRE(read.footprints[0].pads[0].maskExpansion == Coord{0});
    REQUIRE(read.footprints[0].pads[0].noPaste);
    REQUIRE(read.footprints[0].pads[1].pasteShrink == fromMm(0.1));
    REQUIRE_FALSE(read.footprints[1].maskExpansion.has_value());

    // The stencil: an opening 0.2 x 0.2 mm in a stencil 0.12 mm thick has the area ratio 0.42.
    REQUIRE(count(drc::check(board), "paste_ratio") == 0);
    board.footprints[1].pads[0].width = board.footprints[1].pads[0].height = fromMm(0.24);
    REQUIRE(count(drc::check(board), "paste_ratio") == 1);
    board.rules.stencilThickness = fromMm(0.08);  // a thinner stencil lets it go: 0.2 / (4 * 0.08) = 0.63, still short
    REQUIRE(count(drc::check(board), "paste_ratio") == 1);
    board.rules.stencilThickness = fromMm(0.07);  // 0.71
    REQUIRE(count(drc::check(board), "paste_ratio") == 0);
    // The aspect ratio: an opening 0.14 mm wide in a stencil 0.12 mm thick is too narrow (1.17 < 1.5).
    board.rules.stencilThickness = fromMm(0.12);
    REQUIRE(count(drc::check(board), "paste_aspect") == 0);
    board.footprints[1].pads[0].width = fromMm(0.18);
    board.footprints[1].pads[0].height = fromMm(2);
    REQUIRE(count(drc::check(board), "paste_aspect") == 1);
    // A fully rounded opening 0.5 mm across in a stencil 0.2 mm thick: the area ratio of the circle, 0.625.
    board.footprints[1].pads[0].width = board.footprints[1].pads[0].height = fromMm(0.54);
    board.footprints[1].pads[0].shape = PadShape::RoundRect;
    board.footprints[1].pads[0].cornerRatio = 0.5;
    board.rules.stencilThickness = fromMm(0.2);
    REQUIRE(count(drc::check(board), "paste_ratio") == 1);
    // The limits are the board's own: a maker content with 0.6 lets it pass.
    board.rules.pasteAreaRatio = 0.6;
    REQUIRE(count(drc::check(board), "paste_ratio") == 0);
    board.rules.pasteAreaRatio = 0.66;
    // Paste beyond the pad is found when asked for.
    board.rules.severity["paste_outside"] = Severity::Warning;
    REQUIRE(count(drc::check(board), "paste_outside") == 0);
    board.footprints[1].pads[0].pasteShrink = fromMm(-0.05);
    REQUIRE(count(drc::check(board), "paste_outside") == 1);
    board.rules.stencilThickness = 0;
    REQUIRE(count(drc::check(board), "paste_ratio") == 0);

    // The bill of materials: one part number at two different parts is a mistake in one of them.
    board.footprints[1].value = "10k";
    board.footprints[2].value = "10k";
    board.footprints[1].fields["mpn"] = board.footprints[2].fields["mpn"] = "RC0402FR-0710KL";
    REQUIRE(count(drc::check(board), "mpn_conflict") == 0);
    board.footprints[2].value = "22k";
    REQUIRE(count(drc::check(board), "mpn_conflict") == 1);
    // Who makes it and where it is bought are asked only when the rules say so.
    REQUIRE(count(drc::check(board), "missing_manufacturer") == 0);
    board.rules.severity["missing_manufacturer"] = Severity::Warning;
    board.rules.severity["missing_supplier"] = Severity::Warning;
    REQUIRE(count(drc::check(board), "missing_manufacturer") == 3);
    board.footprints[1].fields["manufacturer"] = "Yageo";
    board.footprints[1].fields["supplier_pn"] = "C25744";
    REQUIRE(count(drc::check(board), "missing_manufacturer") == 2);
    REQUIRE(count(drc::check(board), "missing_supplier") == 2);

    // Against the suppliers' offers kept with the board, when asked: a number no supplier has, one nobody
    // has in stock. Parts 1 and 2 carry RC0402FR-0710KL; part 1 also the LCSC number C25744.
    board.rules.severity["mpn_not_offered"] = Severity::Warning;
    REQUIRE(count(drc::check(board), "mpn_not_offered") == 0);   // no offers kept: nothing to check against
    Offer mouser;
    mouser.supplier = "Mouser";
    mouser.mpn = "RC0402FR-0710KL";
    mouser.stock = 0;
    mouser.breaks = {{1, 0.1}};
    board.offers = {mouser};
    REQUIRE(count(drc::check(board), "mpn_not_offered") == 2);   // offered, but nowhere in stock
    board.offers[0].stock = 5000;
    REQUIRE(count(drc::check(board), "mpn_not_offered") == 0);
    board.footprints[2].fields["mpn"] = "RC0402FR-0710KLX";        // a typing error
    const drc::Report typo = drc::check(board);
    REQUIRE(count(typo, "mpn_not_offered") == 1);
    REQUIRE(std::any_of(typo.violations.begin(), typo.violations.end(), [](const drc::Violation& v) { return v.message.find("no supplier offers RC0402FR-0710KLX") != std::string::npos; }));
    board.rules.severity.erase("mpn_not_offered");
    REQUIRE(count(drc::check(board), "mpn_not_offered") == 0);   // off unless asked for
}

TEST_CASE("An area where parts are not allowed") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 10, 10)};
    Keepout area;
    area.outline = {{fromMm(9), fromMm(9)}, {fromMm(20), fromMm(9)}, {fromMm(20), fromMm(15)}, {fromMm(9), fromMm(15)}};
    board.keepouts = {area};
    REQUIRE(count(drc::check(board), "keepout_part") == 0);  // an area for copper only
    board.keepouts[0].parts = true;
    board.keepouts[0].copper = false;
    REQUIRE(count(drc::check(board), "keepout_part") == 1);
    board.footprints[0].position.x = fromMm(4);  // out of it
    REQUIRE(count(drc::check(board), "keepout_part") == 0);
    board.footprints[0].position.x = fromMm(10);
    board.keepouts[0].layer = board.copperLayers - 1;  // the back only
    REQUIRE(count(drc::check(board), "keepout_part") == 0);
    board.footprints[0].side = Side::Back;
    REQUIRE(count(drc::check(board), "keepout_part") == 1);
    // A small area wholly under a part counts too.
    board.keepouts[0].outline = {{fromMm(9.9), fromMm(9.9)}, {fromMm(10.1), fromMm(9.9)}, {fromMm(10.1), fromMm(10.1)}, {fromMm(9.9), fromMm(10.1)}};
    REQUIRE(count(drc::check(board), "keepout_part") == 1);

    // An area for parts only does not stop copper.
    board.tracks.push_back({0, board.copperLayers - 1, {fromMm(9.5), fromMm(10)}, {fromMm(10.5), fromMm(10)}, fromMm(0.2)});
    REQUIRE(count(drc::check(board), "keepout") == 0);
    board.keepouts[0].copper = true;
    REQUIRE(count(drc::check(board), "keepout") == 1);

    // An area where only vias (or only poured copper) are kept out lets the track through, not a via.
    board.keepouts[0].tracks = false;
    REQUIRE(count(drc::check(board), "keepout") == 0);
    board.vias.push_back({0, {fromMm(10), fromMm(10)}, fromMm(0.6), fromMm(0.3)});
    REQUIRE(count(drc::check(board), "keepout") == 1);
    board.keepouts[0].vias = false;
    REQUIRE(count(drc::check(board), "keepout") == 0);
    const std::string kept = (std::filesystem::temp_directory_path() / "ctrleda-keepout-vias.ctrlboard").string();
    io::saveBoard(board, kept);
    REQUIRE(io::loadBoard(kept).keepouts == board.keepouts);
    board.vias.pop_back();
    board.keepouts[0].tracks = board.keepouts[0].vias = true;

    const std::string path = (std::filesystem::temp_directory_path() / "ctrleda-keepout-parts.ctrlboard").string();
    board.keepouts[0].copper = false;
    io::saveBoard(board, path);
    REQUIRE(io::loadBoard(path).keepouts == board.keepouts);
}

TEST_CASE("The reference of a part printed over a pad is found when the rules ask") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    Footprint part = test::chip("R1", 10, 10);
    FootprintGraphic name;
    name.kind = FootprintGraphic::Kind::Text;
    name.layer = DrawLayer::Silkscreen;
    name.text = "${REFERENCE}";
    name.a = {0, fromMm(2)};  // above the part
    name.size = fromMm(1);
    name.width = fromMm(0.15);
    part.graphics.push_back(name);
    board.footprints = {part, test::chip("R2", 10, 12)};  // R2 stands under the text of R1
    REQUIRE(count(drc::check(board), "silk_text_over_pad") == 0);  // not asked
    board.rules.severity["silk_text_over_pad"] = Severity::Warning;
    REQUIRE(count(drc::check(board), "silk_text_over_pad") == 1);
    board.footprints[1].position.y = fromMm(5);  // away
    REQUIRE(count(drc::check(board), "silk_text_over_pad") == 0);
    board.footprints[0].graphics.back().a = {0, 0};  // the text moved over the part's own pads
    REQUIRE(count(drc::check(board), "silk_text_over_pad") == 1);
}

TEST_CASE("Texts of different parts printed over each other are reported when the rules ask for it") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    const auto named = [](const char* reference, double x, double y) {
        Footprint part = test::chip(reference, x, y);
        FootprintGraphic name;
        name.kind = FootprintGraphic::Kind::Text;
        name.layer = DrawLayer::Silkscreen;
        name.text = "${REFERENCE}";
        name.a = {0, fromMm(2)};  // above the part
        name.size = fromMm(1);
        name.width = fromMm(0.15);
        part.graphics.push_back(name);
        return part;
    };
    // R1 and R2 stand side by side, their names 0.5 mm apart in X: the letters cross.
    board.footprints = {named("R1", 10, 10), named("R2", 10.5, 10), named("R3", 30, 10)};
    REQUIRE(count(drc::check(board), "silk_text_overlap") == 0);  // not asked
    board.rules.severity["silk_text_overlap"] = Severity::Warning;
    const drc::Report found = drc::check(board);
    REQUIRE(count(found, "silk_text_overlap") == 1);
    for (const drc::Violation& violation : found.violations) {
        if (violation.type != "silk_text_overlap") continue;
        REQUIRE(violation.message.find("R1") != std::string::npos);
        REQUIRE(violation.message.find("R2") != std::string::npos);
        REQUIRE(std::abs(toMm(violation.at.x) - 10.25) < 1.5);
        REQUIRE(std::abs(toMm(violation.at.y) - 12.0) < 1.0);
    }
    // Far enough apart there is nothing.
    board.footprints[1].position.x = fromMm(16);
    REQUIRE(count(drc::check(board), "silk_text_overlap") == 0);
    // On the other side of the board it is another print.
    board.footprints[1].position.x = fromMm(10.5);
    board.footprints[1].side = Side::Back;
    REQUIRE(count(drc::check(board), "silk_text_overlap") == 0);
    board.footprints[1].side = Side::Front;
    // A text of the board across the name of R3.
    FootprintGraphic note;
    note.kind = FootprintGraphic::Kind::Text;
    note.layer = DrawLayer::Silkscreen;
    note.text = "LOGO";
    note.a = {fromMm(30), fromMm(12)};
    note.size = fromMm(1);
    note.width = fromMm(0.15);
    board.drawings = {note};
    const drc::Report both = drc::check(board);
    REQUIRE(count(both, "silk_text_overlap") == 2);
    REQUIRE(std::any_of(both.violations.begin(), both.violations.end(), [](const drc::Violation& v) { return v.type == "silk_text_overlap" && v.message.find("of the board") != std::string::npos; }));
    // A text on the fabrication layer is not printed.
    board.drawings[0].layer = DrawLayer::Fabrication;
    REQUIRE(count(drc::check(board), "silk_text_overlap") == 1);

    // Tidied, the texts stand apart from each other and from the pads; a second run finds nothing to do.
    board.drawings[0].layer = DrawLayer::Silkscreen;
    board.rules.severity["silk_text_over_pad"] = Severity::Warning;
    REQUIRE(count(drc::check(board), "silk_text_overlap") == 2);
    int stuck = 0;
    const Point noteAt = board.drawings[0].a;
    REQUIRE(tidySilkTexts(board, &stuck) >= 2);
    REQUIRE(stuck == 0);
    REQUIRE(count(drc::check(board), "silk_text_overlap") == 0);
    REQUIRE(count(drc::check(board), "silk_text_over_pad") == 0);
    REQUIRE(board.drawings[0].a == noteAt);  // a text of the board stays; the texts of the parts give way
    REQUIRE(tidySilkTexts(board, &stuck) == 0);
    // Texts on the two sides of the board are printed apart: nothing moves.
    Board twoSides;
    twoSides.setRectangularOutline(fromMm(40), fromMm(20));
    twoSides.footprints = {named("R1", 10, 10), named("R2", 10.5, 10)};
    twoSides.footprints[1].side = Side::Back;
    REQUIRE(tidySilkTexts(twoSides, &stuck) == 0);

    // A line and a circle printed on the board, and the outline of another part: a name lying across
    // them moves off them; one clear of them stays.
    Board lines;
    lines.setRectangularOutline(fromMm(60), fromMm(40));
    lines.footprints = {named("R1", 10, 10), named("R2", 30, 10), named("R3", 45, 20)};
    FootprintGraphic line;
    line.kind = FootprintGraphic::Kind::Line;
    line.layer = DrawLayer::Silkscreen;
    line.width = fromMm(0.15);
    line.a = {fromMm(5), fromMm(12)};
    line.b = {fromMm(15), fromMm(12)};   // straight through the name of R1 (at y = 12)
    FootprintGraphic ring = line;
    ring.kind = FootprintGraphic::Kind::Circle;
    ring.a = {fromMm(30), fromMm(12)};
    ring.radius = fromMm(0.6);           // round the middle of the name of R2
    lines.drawings = {line, ring};
    // R3's own body outline is drawn on its part; a square of silkscreen beside it on the board, over R3's name.
    FootprintGraphic box = line;
    box.kind = FootprintGraphic::Kind::Polygon;
    box.points = {{fromMm(43), fromMm(21.6)}, {fromMm(47), fromMm(21.6)}, {fromMm(47), fromMm(22.4)}, {fromMm(43), fromMm(22.4)}};
    lines.drawings.push_back(box);
    lines.footprints.push_back(named("R4", 10, 30));
    const Point r4Name = footprintPoint(lines.footprints[3], lines.footprints[3].graphics.back().a);
    REQUIRE(tidySilkTexts(lines, &stuck) == 3);
    REQUIRE(stuck == 0);
    // Each moved name is now clear of the drawings: printed as strokes, none of them touches a line of the board.
    for (const PlacedGraphic& placed : placedGraphics(lines)) {
        if (placed.graphic->kind != FootprintGraphic::Kind::Text || placed.footprint < 0) continue;
        const double half = static_cast<double>(textPenWidth(*placed.graphic)) / 2;
        for (const auto& [from, to] : placedTextStrokes(placed)) {
            const Shape stroke = Shape::capsule(toVec(from), toVec(to), half);
            REQUIRE(distance(stroke, Shape::capsule(toVec(line.a), toVec(line.b), static_cast<double>(line.width) / 2)) > 0);
            for (std::size_t k = 0; k < box.points.size(); ++k) {
                REQUIRE(distance(stroke, Shape::capsule(toVec(box.points[k]), toVec(box.points[(k + 1) % 4]), static_cast<double>(box.width) / 2)) > 0);
            }
        }
    }
    REQUIRE(footprintPoint(lines.footprints[3], lines.footprints[3].graphics.back().a) == r4Name);   // R4 had nothing in its way
    REQUIRE(tidySilkTexts(lines, &stuck) == 0);
}

TEST_CASE("Parts in each other's room, silkscreen over pads and loose track ends") {
    const auto withCourtyard = [](Footprint footprint) {
        // A courtyard 3.2 x 1.6 mm around the part, and a silkscreen line above it.
        const double x = 1.6, y = 0.8;
        const double corners[5][2] = {{-x, -y}, {x, -y}, {x, y}, {-x, y}, {-x, -y}};
        for (int i = 0; i < 4; ++i) {
            FootprintGraphic line;
            line.layer = DrawLayer::Courtyard;
            line.a = {fromMm(corners[i][0]), fromMm(corners[i][1])};
            line.b = {fromMm(corners[i + 1][0]), fromMm(corners[i + 1][1])};
            line.width = fromMm(0.05);
            footprint.graphics.push_back(line);
        }
        FootprintGraphic silk;
        silk.layer = DrawLayer::Silkscreen;
        silk.a = {fromMm(-0.4), fromMm(0.7)};
        silk.b = {fromMm(0.4), fromMm(0.7)};
        silk.width = fromMm(0.12);
        footprint.graphics.push_back(silk);
        return footprint;
    };
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {withCourtyard(test::chip("R1", 10, 10)), withCourtyard(test::chip("R2", 14, 10))};
    REQUIRE(drc::check(board).clean());  // 0.8 mm between the courtyards

    // Side by side with the courtyards touching: fine. A little closer: not.
    board.footprints[1].position.x = fromMm(13.2);
    REQUIRE(count(drc::check(board), "courtyard_overlap") == 0);
    board.footprints[1].position.x = fromMm(13.0);
    REQUIRE(count(drc::check(board), "courtyard_overlap") == 1);
    // Parts on opposite sides do not take each other's room.
    board.footprints[1].side = Side::Back;
    REQUIRE(count(drc::check(board), "courtyard_overlap") == 0);
    board.footprints[1].side = Side::Front;
    // A part turned by 45 degrees is measured as it stands.
    board.footprints[1].position = {fromMm(12.8), fromMm(11.9)};
    board.footprints[1].rotation = 45;
    REQUIRE(count(drc::check(board), "courtyard_overlap") == 0);
    board.footprints[1].position.y = fromMm(11.3);
    REQUIRE(count(drc::check(board), "courtyard_overlap") == 1);
    // An L-shaped courtyard is measured as it is drawn: a small part may stand in the corner the box
    // around the L would claim, but not on the L itself.
    {
        Board shaped;
        shaped.setRectangularOutline(fromMm(40), fromMm(40));
        Footprint large = test::chip("U1", 10, 10);
        const double ell[7][2] = {{-4, -4}, {4, -4}, {4, 0}, {0, 0}, {0, 4}, {-4, 4}, {-4, -4}};
        for (int i = 0; i < 6; ++i) {
            FootprintGraphic line;
            line.layer = DrawLayer::Courtyard;
            line.a = {fromMm(ell[i][0]), fromMm(ell[i][1])};
            line.b = {fromMm(ell[i + 1][0]), fromMm(ell[i + 1][1])};
            line.width = fromMm(0.05);
            large.graphics.push_back(line);
        }
        shaped.footprints = {large, withCourtyard(test::chip("R1", 12.5, 12.5))};  // in the free corner of the L
        REQUIRE(count(drc::check(shaped), "courtyard_overlap") == 0);
        shaped.footprints[1].position = {fromMm(12.5), fromMm(8)};                 // on the foot of the L
        REQUIRE(count(drc::check(shaped), "courtyard_overlap") == 1);
        shaped.footprints[1].position = {fromMm(11.5), fromMm(12.5)};              // across the inner corner
        REQUIRE(count(drc::check(shaped), "courtyard_overlap") == 1);
        shaped.rules.courtyardClearance = fromMm(1);
        shaped.footprints[1].position = {fromMm(12.5), fromMm(12.5)};              // 0.9 mm from the L: too close now
        REQUIRE(count(drc::check(shaped), "courtyard_overlap") == 1);
    }
    // Room asked for between parts.
    board.footprints[1].rotation = 0;
    board.footprints[1].position = {fromMm(13.4), fromMm(10)};
    REQUIRE(drc::check(board).clean());
    board.rules.courtyardClearance = fromMm(0.5);
    REQUIRE(count(drc::check(board), "courtyard_overlap") == 1);
    board.rules.courtyardClearance = 0;

    // R2 below R1 so that the silkscreen line of R2 lies over the pads of... nothing yet.
    board.footprints[1].position = {fromMm(10), fromMm(7)};
    REQUIRE(drc::check(board).clean());
    // A test point pushed under the silkscreen line of R1: a warning, not an error.
    board.footprints.push_back(test::testPoint("TP1", 10, 10.9, 0.5));
    drc::Report report = drc::check(board);
    REQUIRE(count(report, "silk_over_pad") == 1);
    REQUIRE(report.warnings() == 1);
    REQUIRE(report.errors() == 0);
    // What is drawn on the board itself counts too: a line and a text over the pad of R2, not one beside it.
    {
        Board drawn = board;
        drawn.footprints.pop_back();
        REQUIRE(drc::check(drawn).clean());
        const Point pad = padPosition(drawn.footprints[1], drawn.footprints[1].pads[0]);
        FootprintGraphic line;
        line.kind = FootprintGraphic::Kind::Line;
        line.layer = DrawLayer::Silkscreen;
        line.width = fromMm(0.15);
        line.a = {pad.x - fromMm(2), pad.y};
        line.b = {pad.x + fromMm(2), pad.y};
        drawn.drawings.push_back(line);
        REQUIRE(count(drc::check(drawn), "silk_over_pad") == 1);
        drawn.drawings[0].a.y = drawn.drawings[0].b.y = pad.y - fromMm(3);
        REQUIRE(count(drc::check(drawn), "silk_over_pad") == 0);
        FootprintGraphic text;
        text.kind = FootprintGraphic::Kind::Text;
        text.layer = DrawLayer::Silkscreen;
        text.text = "HHH";
        text.size = fromMm(1);
        text.a = pad;
        drawn.drawings.push_back(text);
        REQUIRE(count(drc::check(drawn), "silk_over_pad") == 1);
        drawn.drawings[1].back = true;  // on the other side of the board: not over this pad
        REQUIRE(count(drc::check(drawn), "silk_over_pad") == 0);
    }
    // The weight of a kind of finding is set by the rules of the board.
    board.rules.severity["silk_over_pad"] = Severity::Error;
    REQUIRE(drc::check(board).errors() == 1);
    board.rules.severity["silk_over_pad"] = Severity::Ignore;
    REQUIRE(drc::check(board).clean());
    REQUIRE(drc::severityOf(board, "silk_over_pad") == Severity::Ignore);
    REQUIRE(drc::severityOf(board, "short") == Severity::Error);

    // A track from a pad into the open; one that ends on the other pad of its net does not dangle.
    test::connect(board, "A", "R1", "1");
    test::connect(board, "A", "R2", "1");
    const int net = board.findNet("A");
    board.tracks.push_back({net, 0, {fromMm(9.2), fromMm(10)}, {fromMm(6), fromMm(10)}, fromMm(0.25)});
    report = drc::check(board);
    REQUIRE(count(report, "dangling_track") == 1);
    board.tracks[0].b = {fromMm(9.2), fromMm(7)};
    REQUIRE(count(drc::check(board), "dangling_track") == 0);
    REQUIRE(drc::checkTypes().size() == 37);
}

TEST_CASE("A pad beside a hole of its own footprint is the footprint's matter") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    // A socket: a pad 0.1 mm from its own locating hole.
    Footprint socket = test::testPoint("J1", 10, 10, 0.6);
    Pad hole;
    hole.type = PadType::Mechanical;
    hole.drill = fromMm(0.6);
    hole.offset = {fromMm(0.7), 0};
    socket.pads.push_back(hole);
    board.footprints = {socket};
    REQUIRE(count(drc::check(board), "hole_clearance") == 0);
    // The pad of another part that near is reported.
    board.footprints.push_back(test::testPoint("TP1", 11.4, 10, 0.6));
    REQUIRE(count(drc::check(board), "hole_clearance") == 1);
}

TEST_CASE("Parts that stand in each other's room are found for showing") {
    core::Board board;
    board.setRectangularOutline(core::fromMm(40), core::fromMm(20));
    core::Footprint part;
    part.name = "BOX";
    core::FootprintGraphic yard;
    yard.kind = core::FootprintGraphic::Kind::Polygon;
    yard.layer = core::DrawLayer::Courtyard;
    yard.points = {{-core::fromMm(2), -core::fromMm(1)}, {core::fromMm(2), -core::fromMm(1)}, {core::fromMm(2), core::fromMm(1)}, {-core::fromMm(2), core::fromMm(1)}};
    part.graphics.push_back(yard);
    for (int i = 0; i < 3; ++i) {
        part.reference = "U" + std::to_string(i + 1);
        part.position = {core::fromMm(10 + (i == 2 ? 20 : 3 * i)), core::fromMm(10)};
        board.footprints.push_back(part);
    }
    // U1 and U2 overlap by a millimetre, U3 stands apart.
    const auto clashes = drc::courtyardClashes(board);
    REQUIRE(clashes.size() == 2);
    CHECK(clashes[0].footprint == 0);
    CHECK(clashes[1].footprint == 1);
    // On the other side of the board a part is in nobody's way.
    board.footprints[1].side = core::Side::Back;
    CHECK(drc::courtyardClashes(board).empty());
}

TEST_CASE("Texts printed over pads are moved beside them") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.rules.severity["silk_text_over_pad"] = Severity::Warning;
    for (int i = 0; i < 2; ++i) {
        Footprint part = test::chip(i ? "R2" : "R1", i ? 20 : 8, 10);
        FootprintGraphic name;
        name.kind = FootprintGraphic::Kind::Text;
        name.layer = DrawLayer::Silkscreen;
        name.text = "${REFERENCE}";
        name.size = fromMm(1);
        name.a = i ? Point{0, fromMm(2.5)} : Point{0, 0};  // the first right over its own pads
        part.graphics.push_back(name);
        board.footprints.push_back(part);
    }
    board.footprints[0].rotation = 90;
    const auto over = [](const Board& b) {
        int found = 0;
        for (const drc::Violation& violation : drc::check(b).violations) found += violation.type == "silk_text_over_pad";
        return found;
    };
    REQUIRE(over(board) > 0);
    const Point stays = board.footprints[1].graphics.back().a;
    int stuck = -1;
    CHECK(ctrleda::core::tidySilkTexts(board, &stuck) == 1);
    CHECK(stuck == 0);
    CHECK(over(board) == 0);
    CHECK(board.footprints[1].graphics.back().a == stays);  // the text that was clear stayed
    const Point now = board.footprints[0].graphics.back().a;
    CHECK(std::hypot(static_cast<double>(now.x), static_cast<double>(now.y)) < 4e6);  // near, not across the board
    CHECK(ctrleda::core::tidySilkTexts(board) == 0);
}

TEST_CASE("The limits of every board maker can be put into the rules") {
    for (const char* id : {"jlcpcb", "jlcpcb-4l", "pcbway", "elecrow", "eurocircuits", "aisler-hasl", "aisler-enig", "aisler-4l-enig"}) {
        Rules rules;
        INFO(id);
        REQUIRE(applyRuleProfile(rules, id));
        // A via of the smallest size has the ring the maker asks for, and new copper is not below the limits.
        CHECK(rules.minViaDiameter - rules.minViaDrill >= 2 * rules.minAnnularRing - 1000);
        CHECK(rules.trackWidth >= rules.minTrackWidth);
        CHECK(rules.viaDrill >= rules.minViaDrill);
        CHECK(rules.clearance > 0);
        CHECK(rules.edgeClearance >= fromMm(0.2));
    }
    Rules four;
    REQUIRE(applyRuleProfile(four, "jlcpcb-4l"));
    CHECK(four.minTrackWidth == fromMm(0.09));
    CHECK(four.minViaDiameter == fromMm(0.45));
    Rules crow;
    REQUIRE(applyRuleProfile(crow, "elecrow"));
    CHECK(crow.minTrackWidth == fromMm(0.15));
    CHECK(crow.minViaDrill == fromMm(0.3));
    CHECK(ruleProfiles().size() == 10);
    {
        Rules thick;
        REQUIRE(applyRuleProfile(thick, "pcbway-3oz"));
        CHECK(thick.clearance == fromMm(0.2));
        CHECK(thick.minTrackWidth == fromMm(0.2));
    }
}

TEST_CASE("Blind and buried vias are checked only against what shares their layers") {
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int a = board.addNet("A"), b = board.addNet("B");
    Via blind{a, {fromMm(10), fromMm(10)}, fromMm(0.6), fromMm(0.3)};
    setViaLayers(board, blind, 0, 1);
    board.vias.push_back(blind);
    // A track of another net right over it on the back: nothing wrong. The same on In1: a short.
    board.tracks.push_back({b, 3, {fromMm(5), fromMm(10)}, {fromMm(15), fromMm(10)}, fromMm(0.2)});
    const auto shorts = [&] {
        int count = 0;
        for (const drc::Violation& v : drc::check(board).violations) count += v.type == "clearance" || v.type == "short";
        return count;
    };
    REQUIRE(shorts() == 0);
    board.tracks[0].layer = 1;
    REQUIRE(shorts() > 0);
    board.tracks.clear();
    // A buried via under it in the other half of the board: their holes never meet. One sharing In1 does.
    const auto holes = [&] {
        int count = 0;
        for (const drc::Violation& v : drc::check(board).violations) count += v.type == "hole_to_hole";
        return count;
    };
    Via under{b, {fromMm(10.1), fromMm(10)}, fromMm(0.6), fromMm(0.3)};
    setViaLayers(board, under, 2, 3);
    board.vias.push_back(under);
    REQUIRE(holes() == 0);
    REQUIRE(shorts() == 0);
    setViaLayers(board, board.vias[1], 1, 3);
    REQUIRE(holes() == 1);
    REQUIRE(shorts() > 0);
}

TEST_CASE("Tracks of a class with an impedance are compared with the build of the board") {
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    const int rf = board.addNet("RF_OUT"), other = board.addNet("LED");
    // The usual build of four layers: 0.2 mm of prepreg under the outer layers.
    const Coord fits = widthForImpedance(board, 0, 50);
    REQUIRE(fits > fromMm(0.25));
    REQUIRE(fits < fromMm(0.45));
    REQUIRE(fits % 1'000 == 0);
    REQUIRE(trackImpedance(board, 0, fits) == Catch::Approx(50).margin(0.3));
    REQUIRE(trackImpedance(board, 0, fromMm(0.1)) > trackImpedance(board, 0, fromMm(0.5)));
    // An inner layer is a stripline near one plane: narrower for the same impedance.
    const Coord inner = widthForImpedance(board, 1, 50);
    REQUIRE(inner > 0);
    REQUIRE(inner < fits);
    REQUIRE(widthForImpedance(board, 0, 500) == 0);
    REQUIRE(widthForImpedance(board, 0, 0) == 0);
    REQUIRE(trackImpedance(board, 9, fromMm(0.2)) == 0);
    {
        Board single;
        single.copperLayers = 1;
        REQUIRE(trackImpedance(single, 0, fromMm(0.3)) == 0);
        REQUIRE(widthForImpedance(single, 0, 50) == 0);
    }

    board.tracks.push_back({rf, 0, {fromMm(5), fromMm(5)}, {fromMm(15), fromMm(5)}, fits});
    board.tracks.push_back({rf, 0, {fromMm(15), fromMm(5)}, {fromMm(25), fromMm(5)}, fromMm(0.15)});   // far too narrow
    board.tracks.push_back({rf, 0, {fromMm(25), fromMm(5)}, {fromMm(30), fromMm(5)}, fromMm(0.12)});   // and worse
    board.tracks.push_back({other, 0, {fromMm(5), fromMm(15)}, {fromMm(15), fromMm(15)}, fromMm(0.15)});
    const auto found = [&] {
        std::vector<drc::Violation> hits;
        for (const drc::Violation& violation : drc::check(board).violations) {
            if (violation.type == "impedance") hits.push_back(violation);
        }
        return hits;
    };
    REQUIRE(found().empty());   // nothing asked, nothing checked
    NetClass radio;
    radio.name = "RF";
    radio.patterns = {"RF_*"};
    radio.impedance = 50;
    board.rules.classes.push_back(radio);
    REQUIRE(impedanceOf(board, rf) == 50);
    REQUIRE(impedanceOf(board, other) == 0);
    // A new track of the net gets the width that fits its layer; a width given by the class or the net goes first.
    REQUIRE(board.trackWidthOn(rf, 0) == fits);
    REQUIRE(board.trackWidthOn(rf, 1) == inner);
    REQUIRE(board.trackWidthOn(other, 0) == board.rules.trackWidth);
    REQUIRE(board.trackWidthOf(rf) == board.rules.trackWidth);
    board.rules.classes[0].trackWidth = fromMm(0.3);
    REQUIRE(board.trackWidthOn(rf, 0) == fromMm(0.3));
    board.rules.classes[0].trackWidth = 0;
    board.nets[static_cast<std::size_t>(rf)].trackWidth = fromMm(0.25);
    REQUIRE(board.trackWidthOn(rf, 0) == fromMm(0.25));
    board.nets[static_cast<std::size_t>(rf)].trackWidth = 0;
    board.rules.classes[0].impedance = 900;   // no width gives it: the width of the rules
    REQUIRE(board.trackWidthOn(rf, 0) == board.rules.trackWidth);
    board.rules.classes[0].impedance = 50;
    // One finding for the net on the layer, at the track furthest off, with the width that would fit.
    std::vector<drc::Violation> hits = found();
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].at == Point{fromMm(27.5), fromMm(5)});
    REQUIRE(hits[0].layer == 0);
    REQUIRE(hits[0].message.find("RF_OUT on F.Cu") != std::string::npos);
    REQUIRE(hits[0].message.find("15") != std::string::npos);   // 15 mm of it are off
    REQUIRE(hits[0].requiredMm == Catch::Approx(toMm(fits)));
    REQUIRE(hits[0].severity == Severity::Warning);
    // Within a tenth is fine.
    board.tracks[1].width = fits + fromMm(0.02);
    board.tracks[2].width = fits - fromMm(0.02);
    REQUIRE(found().empty());
    // The class is kept in the file.
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.rules.classes.size() == 1);
    REQUIRE(loaded.rules.classes[0].impedance == 50);
    REQUIRE(loaded.rules == board.rules);
}

TEST_CASE("A text printed over a drawing of the silkscreen is reported when the rules ask for it") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    FootprintGraphic text;
    text.kind = FootprintGraphic::Kind::Text;
    text.layer = DrawLayer::Silkscreen;
    text.text = "HELLO";
    text.a = {fromMm(20), fromMm(10)};
    text.size = fromMm(2);
    text.width = fromMm(0.2);
    FootprintGraphic line;
    line.layer = DrawLayer::Silkscreen;
    line.a = {fromMm(5), fromMm(10)};
    line.b = {fromMm(35), fromMm(10)};
    line.width = fromMm(0.15);
    FootprintGraphic ring;
    ring.kind = FootprintGraphic::Kind::Circle;
    ring.layer = DrawLayer::Silkscreen;
    ring.a = {fromMm(20), fromMm(10)};
    ring.radius = fromMm(8);   // round the text, not through it
    ring.width = fromMm(0.15);
    board.drawings = {text, line, ring};
    const auto count = [&] {
        int hits = 0;
        for (const drc::Violation& violation : drc::check(board).violations) hits += violation.type == "silk_text_over_drawing";
        return hits;
    };
    CHECK(count() == 0);
    board.rules.severity["silk_text_over_drawing"] = Severity::Warning;
    CHECK(count() == 1);
    board.drawings[1].a.y = board.drawings[1].b.y = fromMm(14);   // beside it
    CHECK(count() == 0);
    board.drawings[2].radius = fromMm(1.5);   // through the letters
    CHECK(count() == 1);
    board.drawings[2].radius = fromMm(8);
    board.drawings[2].filled = true;          // the letters inside the ink
    CHECK(count() == 1);
}

TEST_CASE("A coplanar waveguide: its impedance, the pour at its gap and the check for ground beside it") {
    // Against field solutions of thin copper (finite differences, 5 um grid).
    const double solved[][5] = {{0.35, 0.2, 0.2, 4.3, 50.40}, {0.3, 0.15, 0.2, 4.3, 53.33}, {1.0, 0.2, 1.5, 4.3, 53.47}, {0.2, 0.1, 0.11, 4.2, 49.21}, {0.5, 1.0, 0.2, 4.3, 42.25}};
    for (const auto& [w, g, h, er, ohms] : solved) CHECK(calc::coplanar(w, g, h, 0, er) == Catch::Approx(ohms).epsilon(0.03));
    const double thick[][6] = {{0.15, 0.1, 0.11, 0.07, 4.2, 45.53}, {0.35, 0.2, 0.2, 0.035, 4.3, 47.08}, {0.9, 0.2, 1.5, 0.035, 4.3, 51.93}, {0.3, 0.15, 0.2, 0.035, 4.3, 48.88}, {0.3, 0.2, 0.2, 0.07, 4.3, 48.13}};
    for (const auto& [w, g, h, t, er, ohms] : thick) CHECK(calc::coplanar(w, g, h, t, er) == Catch::Approx(ohms).epsilon(0.03));
    // A pair between ground, against field solutions of half of it: width, gap of the pair, gap to ground, height, copper.
    const double pairs[][7] = {{0.2, 0.15, 0.2, 0.2, 0, 4.3, 113.13}, {0.3, 0.2, 0.15, 0.2, 0, 4.3, 96.88}, {0.8, 0.2, 0.2, 1.5, 0, 4.3, 86.80}, {0.2, 0.15, 0.2, 0.2, 0.035, 4.3, 100.06}, {0.15, 0.15, 0.1, 0.11, 0.07, 4.2, 83.44}, {0.8, 0.2, 0.2, 1.5, 0.035, 4.3, 80.46}, {0.2, 0.15, 0.5, 0.2, 0.035, 4.3, 102.22}};
    for (const auto& [w, s, g, h, t, er, ohms] : pairs) CHECK(calc::differentialCoplanar(w, s, g, h, t, er) == Catch::Approx(ohms).epsilon(0.03));
    CHECK(calc::differentialCoplanar(20, 0.2, 0.2, 0.1, 0.035, 4.3) > 0);   // a track very wide against the board
    CHECK(calc::differentialCoplanar(0.3, 50, 0.2, 0.2, 0.035, 4.3) <= 2 * calc::coplanar(0.3, 0.2, 0.2, 0.035, 4.3));
    // In air far from any plane: 30 pi K(k')/K(k), and K(k') = K(k) at k = 1/sqrt 2.
    CHECK(calc::coplanar(1, (std::sqrt(2.0) - 1) / 2, 1000, 0, 1) == Catch::Approx(94.25).epsilon(0.001));
    CHECK(calc::ellipticK(0) == Catch::Approx(1.5707963));
    CHECK(calc::ellipticK(0.5) == Catch::Approx(1.6857504));
    CHECK(calc::coplanar(0.3, 0.2, 0.2, 0.035, 4.3) < calc::coplanar(0.3, 0.2, 0.2, 0, 4.3));
    CHECK(calc::coplanar(0.3, 0, 0.2, 0.035, 4.3) == 0);

    Board board;
    board.copperLayers = 2;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    const int rf = board.addNet("RF"), gnd = board.addNet("GND");
    // On two layers 1.5 mm apart a microstrip of 50 ohm is 3 mm wide; between ground it is far narrower.
    const Coord alone = widthForImpedance(board, 0, 50), between = widthForImpedance(board, 0, 50, fromMm(0.2));
    REQUIRE(between > fromMm(0.5));
    REQUIRE(between < alone / 2);
    CHECK(trackImpedance(board, 0, between, fromMm(0.2)) == Catch::Approx(50).margin(0.3));
    NetClass radio;
    radio.name = "RF";
    radio.patterns = {"RF"};
    radio.impedance = 50;
    radio.coplanarGap = fromMm(0.25);
    board.rules.classes.push_back(radio);
    CHECK(coplanarGapOf(board, rf) == fromMm(0.25));
    CHECK(coplanarGapOf(board, gnd) == 0);
    const Coord width = board.trackWidthOn(rf, 0);
    CHECK(width == widthForImpedance(board, 0, 50, fromMm(0.25)));
    {
        // The gap of a pair of such a class is counted with the ground beside it.
        const Coord gap = pairGapForImpedance(board, 0, fromMm(0.8), 90, fromMm(0.2));
        REQUIRE(gap > 0);
        CHECK(pairImpedance(board, 0, fromMm(0.8), gap, fromMm(0.2)) == Catch::Approx(90).margin(0.3));
        CHECK(gap != pairGapForImpedance(board, 0, fromMm(0.8), 90));
    }
    board.tracks.push_back({rf, 0, {fromMm(5), fromMm(10)}, {fromMm(35), fromMm(10)}, width});
    const auto found = [&](const std::string& type) {
        std::vector<drc::Violation> hits;
        for (const drc::Violation& violation : drc::check(board).violations) {
            if (violation.type == type) hits.push_back(violation);
        }
        return hits;
    };
    // No pour yet: no ground beside it.
    REQUIRE(found("coplanar").size() == 1);
    CHECK(found("impedance").empty());
    // The pour has a wider clearance of its own, and still stands 0.25 mm from this track, on both sides.
    Zone pour;
    pour.net = gnd;
    pour.clearance = fromMm(0.6);
    pour.keepIslands = true;   // nothing of GND is on the board yet for it to join
    board.zones.push_back(pour);
    fillZones(board);
    CHECK(found("coplanar").empty());
    CHECK(found("clearance").empty());
    double nearest = 1e300;
    const Shape track = Shape::capsule(toVec(board.tracks[0].a), toVec(board.tracks[0].b), static_cast<double>(width) / 2);
    for (const auto& [a, b] : board.zones[0].fill) {
        nearest = std::min(nearest, distance(track, Shape::capsule(toVec(a), toVec(b), static_cast<double>(board.zones[0].minWidth) / 2)));
    }
    CHECK(nearest == Catch::Approx(0.25e6).margin(0.01e6));
    // A keepout along one side takes the ground away there.
    board.keepouts.push_back({-1, {{fromMm(5), fromMm(11)}, {fromMm(30), fromMm(11)}, {fromMm(30), fromMm(18)}, {fromMm(5), fromMm(18)}}});
    fillZones(board);
    REQUIRE(found("coplanar").size() == 1);
    const Board loaded = io::readBoard(io::writeBoard(board));
    CHECK(loaded.rules == board.rules);
}

TEST_CASE("A class asks for a differential impedance: the gap of its pairs comes from the build of the board") {
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    const int p = board.addNet("USB_DP"), n = board.addNet("USB_DM");
    board.rules.clearance = fromMm(0.1);
    const Coord width = widthForImpedance(board, 0, 50);
    REQUIRE(width > 0);
    // Further apart, more impedance between the two; never more than twice that of one track.
    REQUIRE(pairImpedance(board, 0, width, fromMm(0.1)) < pairImpedance(board, 0, width, fromMm(0.5)));
    REQUIRE(pairImpedance(board, 0, width, fromMm(5)) <= 2 * trackImpedance(board, 0, width));
    const Coord gap = pairGapForImpedance(board, 0, width, 90);
    REQUIRE(gap > fromMm(0.2));
    REQUIRE(gap < fromMm(0.5));
    REQUIRE(gap % 1'000 == 0);
    REQUIRE(pairImpedance(board, 0, width, gap) == Catch::Approx(90).margin(0.3));
    REQUIRE(pairGapForImpedance(board, 0, width, 101) == 0);   // more than twice 50
    REQUIRE(pairGapForImpedance(board, 0, width, 20) == 0);    // they would have to touch
    REQUIRE(pairGapForImpedance(board, 0, width, 0) == 0);
    REQUIRE(pairImpedance(board, 0, width, 0) == 0);
    // What the pair is laid with: the clearance, then the gap of the rules, then the one of its class.
    REQUIRE(pairGapOn(board, p, n, 0, width) == fromMm(0.1));
    board.rules.diffPairGap = fromMm(0.15);
    REQUIRE(pairGapOn(board, p, n, 0, width) == fromMm(0.15));
    NetClass usb;
    usb.name = "USB";
    usb.patterns = {"USB_*"};
    usb.impedance = 50;
    usb.diffImpedance = 90;
    board.rules.classes.push_back(usb);
    REQUIRE(pairGapOn(board, p, n, 0, width) == gap);
    const Coord innerWidth = board.trackWidthOn(p, 1), innerGap = pairGapOn(board, p, n, 1, innerWidth);
    REQUIRE(innerGap > 0);
    REQUIRE(innerGap != gap);
    board.rules.classes[0].diffImpedance = 150;   // cannot be had: the gap of the rules
    REQUIRE(pairGapOn(board, p, n, 0, width) == fromMm(0.15));
    board.rules.classes[0].diffImpedance = 90;

    const std::vector<core::DiffPair> pairs = core::findDiffPairs(board);
    REQUIRE(pairs.size() == 1);
    const auto found = [&] {
        std::vector<drc::Violation> hits;
        for (const drc::Violation& violation : drc::check(board).violations) {
            if (violation.type == "diff_pair_gap") hits.push_back(violation);
        }
        return hits;
    };
    // Laid with the gap of the class: nothing to say, though the gap of the rules is another.
    core::routePairAlong(board, pairs[0], {{fromMm(5), fromMm(5)}, {fromMm(25), fromMm(5)}}, 0, gap, width);
    REQUIRE(found().empty());
    // The same pair on In1 with the gap of the front: wrong there, and the finding names the layer.
    core::routePairAlong(board, pairs[0], {{fromMm(5), fromMm(12)}, {fromMm(25), fromMm(12)}}, 1, innerGap + fromMm(0.2), innerWidth);
    std::vector<drc::Violation> hits = found();
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].layer == 1);
    REQUIRE(hits[0].message.find("on In1.Cu") != std::string::npos);
    REQUIRE(hits[0].message.find("90.0 ohm") != std::string::npos);
    REQUIRE(hits[0].requiredMm == Catch::Approx(toMm(innerGap)));
    // Kept in the file.
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.rules.classes[0].diffImpedance == 90);
    REQUIRE(loaded.rules == board.rules);
}

TEST_CASE("A differential pair that runs apart for too long is found") {
    Board board;
    board.setRectangularOutline(fromMm(60), fromMm(30));
    const int p = board.addNet("USB_P"), n = board.addNet("USB_N");
    const Coord width = fromMm(0.2);
    // Side by side 0.2 mm apart from x 10 to 30; then P goes on alone for 8 mm, N turns away for 5 mm.
    board.tracks.push_back({p, 0, {fromMm(10), fromMm(10)}, {fromMm(30), fromMm(10)}, width});
    board.tracks.push_back({n, 0, {fromMm(10), fromMm(10.4)}, {fromMm(30), fromMm(10.4)}, width});
    board.tracks.push_back({p, 0, {fromMm(30), fromMm(10)}, {fromMm(38), fromMm(10)}, width});
    board.tracks.push_back({n, 0, {fromMm(30), fromMm(10.4)}, {fromMm(30), fromMm(15.4)}, width});
    // N on another layer beside P is not beside it.
    board.tracks.push_back({n, 1, {fromMm(30), fromMm(10.4)}, {fromMm(38), fromMm(10.4)}, width});
    const core::DiffPair pair = core::findDiffPairs(board).at(0);
    const core::DiffPairUncoupled apart = core::diffPairUncoupled(board, pair, fromMm(0.6));
    REQUIRE(apart.length == Catch::Approx(13e6).margin(1e3));   // N: 5 down + 8 on the back
    REQUIRE(core::diffPairUncoupled(board, pair, fromMm(0.6)).at.x > fromMm(30));
    const auto hits = [&] {
        int found = 0;
        for (const drc::Violation& violation : drc::check(board).violations) found += violation.type == "diff_pair_uncoupled";
        return found;
    };
    REQUIRE(hits() == 0);   // off unless the rules ask
    board.rules.diffPairUncoupled = fromMm(10);
    REQUIRE(hits() == 1);
    board.rules.diffPairUncoupled = fromMm(15);
    REQUIRE(hits() == 0);
    // Too far apart to count as beside: everything of both is apart.
    board.rules.diffPairUncoupled = fromMm(10);
    REQUIRE(core::diffPairUncoupled(board, pair, fromMm(0.1)).length == Catch::Approx(33e6).margin(1e3));
    // Kept in the file; not written when off.
    REQUIRE(io::readBoard(io::writeBoard(board)).rules.diffPairUncoupled == fromMm(10));
    REQUIRE(io::writeBoard(Board{}).find("diff_pair_uncoupled") == std::string::npos);
}

TEST_CASE("A micro via is judged by the micro via of the rules") {
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int net = board.addNet("SIG");
    Via small{net, {fromMm(10), fromMm(10)}, fromMm(0.3), fromMm(0.1)};
    setViaLayers(board, small, 0, 1);
    board.vias.push_back(small);
    const auto count = [&](const char* type) {
        int found = 0;
        for (const drc::Violation& violation : drc::check(board).violations) found += violation.type == type;
        return found;
    };
    // Without a micro via in the rules it is a via as any: too small a drill, too small across.
    REQUIRE_FALSE(viaIsMicro(board, board.vias[0]));
    REQUIRE(count("via_drill") == 1);
    REQUIRE(count("via_diameter") == 1);
    board.rules.microViaDiameter = fromMm(0.3);
    board.rules.microViaDrill = fromMm(0.1);
    REQUIRE(viaIsMicro(board, board.vias[0]));
    REQUIRE(count("via_drill") == 0);
    REQUIRE(count("via_diameter") == 0);
    REQUIRE(count("annular_ring") == 0);
    // Smaller still than the micro via of the rules: reported against it.
    board.vias[0].drill = fromMm(0.08);
    REQUIRE(count("via_drill") == 1);
    board.vias[0].drill = fromMm(0.1);
    // The same sizes through three layers or through the board are no micro via.
    setViaLayers(board, board.vias[0], 0, 2);
    REQUIRE_FALSE(viaIsMicro(board, board.vias[0]));
    REQUIRE(count("via_drill") == 1);
    setViaLayers(board, board.vias[0], 0, 3);
    REQUIRE(count("via_drill") == 1);
    // A via between neighbouring layers gets the sizes of the micro via; others keep theirs.
    Via fresh{net, {fromMm(15), fromMm(10)}, fromMm(0.6), fromMm(0.3)};
    sizeIfMicro(board, fresh);
    REQUIRE(fresh.diameter == fromMm(0.6));
    setViaLayers(board, fresh, 2, 1);
    sizeIfMicro(board, fresh);
    REQUIRE(fresh.diameter == fromMm(0.3));
    REQUIRE(fresh.drill == fromMm(0.1));
    // Kept in the file; half a micro via is none.
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.rules == board.rules);
    board.rules.microViaDrill = 0;
    REQUIRE(io::writeBoard(board).find("micro_via") == std::string::npos);
}

TEST_CASE("A slot is judged by its narrow side and by its whole length") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    Footprint part;
    part.reference = "J1";
    part.position = {fromMm(10), fromMm(10)};
    Pad pad;
    pad.name = "1";
    pad.type = PadType::ThroughHole;
    pad.shape = PadShape::Oval;
    pad.width = fromMm(3.6);
    pad.height = fromMm(2.2);
    pad.drill = fromMm(2.85);
    pad.drillHeight = fromMm(1.35);
    part.pads.push_back(pad);
    board.footprints.push_back(part);
    const auto count = [&](const std::string& type) {
        int n = 0;
        for (const drc::Violation& v : drc::check(board).violations) n += v.type == type;
        return n;
    };
    // 0.375 mm of copper along the slot, 0.425 mm across it.
    REQUIRE(count("annular_ring") == 0);
    board.footprints[0].pads[0].width = fromMm(3.0);   // 0.075 mm left at the ends
    REQUIRE(count("annular_ring") == 1);
    board.footprints[0].pads[0].width = fromMm(3.6);

    // A via beside the end of the slot: near the end, though far from the middle of the hole.
    Via via;
    via.position = {fromMm(10) + fromMm(1.425) + fromMm(0.1) + fromMm(0.15), fromMm(10)};
    via.diameter = fromMm(0.6);
    via.drill = fromMm(0.3);
    board.vias.push_back(via);
    REQUIRE(count("hole_to_hole") == 1);
    board.vias[0].position.x += fromMm(1.0);
    REQUIRE(count("hole_to_hole") == 0);
}

TEST_CASE("The silkscreen of the basic packages stays off their pads") {
    for (const char* name : {"SOT-23", "SOT-23-5", "SOT-23-6", "SOT-223", "SOIC-8_3.9mm_P1.27mm", "SOIC-16_3.9mm_P1.27mm", "TSSOP-20_4.4mm_P0.65mm",
                             "QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm", "QFN-16-1EP_3x3mm_P0.5mm_EP1.7x1.7mm", "PinHeader_1x04_P2.54mm",
                             "PinHeader_2x05_P2.54mm"}) {
        INFO(name);
        Board board;
        board.setRectangularOutline(fromMm(40), fromMm(40));
        Footprint part = basicFootprints().at(name);
        part.reference = "U1";
        part.position = {fromMm(20), fromMm(20)};
        board.footprints.push_back(part);
        board.rules.severity["silk_over_pad"] = Severity::Error;
        REQUIRE(count(drc::check(board), "silk_over_pad") == 0);
    }
}

TEST_CASE("The RTL8367RB of Interface_Ethernet_Switch: every pin of the symbol has its pad, the silkscreen stays off them") {
    std::vector<Footprint> footprints;
    std::vector<SymbolDef> symbols;
    io::readLibraryParts(io::readTextFile(CTRLEDA_TEST_DATA "/../../libraries/ctrlLIBRARY/packs/Common/Interface_Ethernet_Switch.ctrllib"), footprints, symbols);
    REQUIRE(footprints.size() == 1);
    REQUIRE(symbols.size() == 1);
    const SymbolDef& rtl = symbols[0];
    REQUIRE(rtl.footprint == footprints[0].name);
    std::set<std::string> pads, pins;
    for (const Pad& pad : footprints[0].pads) pads.insert(pad.name);
    for (const SymbolPin& pin : rtl.pins) pins.insert(pin.number);
    REQUIRE(pins.size() == 129);   // 128 leads and the exposed pad
    REQUIRE(pads == pins);
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(40));
    Footprint part = footprints[0];
    part.reference = "U1";
    part.position = {fromMm(20), fromMm(20)};
    board.footprints.push_back(part);
    board.rules.severity["silk_over_pad"] = Severity::Error;
    REQUIRE(count(drc::check(board), "silk_over_pad") == 0);
}

TEST_CASE("The switch example around the RTL8367RB: its schematic has no problem, every pin of the chip is used or marked open") {
    const Board board = io::loadBoard(std::string(CTRLEDA_TEST_DATA) + "/../../examples/inoswitch/rtl8367rb-5port.ctrlboard");
    const SchConnectivity found = findSchematicNets(board.schematic);
    CHECK(found.problems.empty());
    for (const SchProblem& problem : found.problems) INFO(problem.type + ": " + problem.message);
    // The ten units of the chip are on the sheet; the parts all on the board, parked below it.
    int units = 0;
    for (const SchSymbol& symbol : board.schematic.symbols) units += symbol.reference == "U1";
    CHECK(units == 10);
    CHECK(board.footprints.size() > 90);
    // The pairs of port 0 go to the first jack.
    bool pair = false;
    for (const SchNet& net : found.nets) {
        if (net.name != "P0_MDIA_P") continue;
        pair = std::any_of(net.pins.begin(), net.pins.end(), [](const auto& pin) { return pin.first == "J1" && pin.second == "1"; });
    }
    CHECK(pair);
}

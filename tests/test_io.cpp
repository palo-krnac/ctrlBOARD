#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/KicadImport.h"
#include "ctrlboard/io/Outputs.h"
#include "helpers.h"

using namespace ctrlboard::core;
using namespace ctrlboard;

TEST_CASE("A board survives saving and loading") {
    Board board;
    board.name = "demo";
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(50), fromMm(30));
    board.rules.clearance = fromMm(0.15);
    board.footprints = {test::chip("R1", 10, 10, 90), test::chip("R2", 20, 10)};
    board.footprints[1].side = Side::Back;
    board.footprints[1].value = "10k";
    board.footprints[1].fields["mpn"] = "RC0603FR-0710KL";
    test::connect(board, "VCC", "R1", "1");
    test::connect(board, "VCC", "R2", "1");
    board.nets[board.findNet("VCC")].trackWidth = fromMm(0.5);
    board.tracks.push_back({board.findNet("VCC"), 2, {fromMm(1), fromMm(2)}, {fromMm(3), fromMm(4)}, fromMm(0.5)});
    board.vias.push_back({board.findNet("VCC"), {fromMm(3), fromMm(4)}, fromMm(0.6), fromMm(0.3)});

    const std::string text = io::writeBoard(board);
    const Board loaded = io::readBoard(text);
    REQUIRE(io::writeBoard(loaded) == text);
    REQUIRE(loaded.copperLayers == 4);
    REQUIRE(loaded.footprints[1].side == Side::Back);
    REQUIRE(loaded.footprints[1].fields.at("mpn") == "RC0603FR-0710KL");
    REQUIRE(loaded.footprints[0].pads[0].net == loaded.findNet("VCC"));
    REQUIRE(loaded.tracks[0].layer == 2);
    REQUIRE(loaded.trackWidthOf(loaded.findNet("VCC")) == fromMm(0.5));
}

TEST_CASE("A file that is not a board is refused with a clear message") {
    REQUIRE_THROWS_WITH(io::readBoard("{\"format\": \"other\"}"), "This is not a ctrlBOARD board file");
    REQUIRE_THROWS(io::readBoard("not json"));
}

TEST_CASE("KiCad footprints are imported into the ctrlBOARD model") {
    const std::string kicad = R"((footprint "Demo_SOT-23" (version 20240108) (generator "test")
      (layer "F.Cu")
      (fp_line (start -1 -1) (end 1 -1) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))
      (pad "1" smd roundrect (at -0.9375 -0.95) (size 1.475 0.6) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.25))
      (pad "2" smd roundrect (at -0.9375 0.95) (size 1.475 0.6) (layers "F.Cu" "F.Paste" "F.Mask"))
      (pad "3" smd roundrect (at 0.9375 0 180) (size 1.475 0.6) (layers "F.Cu" "F.Paste" "F.Mask"))
      (pad "4" thru_hole oval (at 3 0) (size 1.7 2.2) (drill 1) (layers "*.Cu" "*.Mask"))
      (pad "" np_thru_hole circle (at 5 0) (size 2 2) (drill 2) (layers "*.Cu" "*.Mask"))
    ))";
    const Footprint footprint = io::importKicadFootprint(kicad);
    REQUIRE(footprint.name == "Demo_SOT-23");
    REQUIRE(footprint.pads.size() == 5);
    // KiCad's Y points down, ctrlBOARD's points up.
    REQUIRE(footprint.pads[0].offset == Point{fromMm(-0.9375), fromMm(0.95)});
    REQUIRE(footprint.pads[0].width == fromMm(1.475));
    REQUIRE(footprint.pads[0].type == PadType::Smd);
    REQUIRE(footprint.pads[2].rotation == 180);
    REQUIRE(footprint.pads[3].type == PadType::ThroughHole);
    REQUIRE(footprint.pads[3].shape == PadShape::Oval);
    REQUIRE(footprint.pads[3].drill == fromMm(1));
    REQUIRE(footprint.pads[4].type == PadType::Mechanical);

    REQUIRE_THROWS(io::importKicadFootprint("(kicad_pcb (version 1))"));
    REQUIRE_THROWS(io::importKicadFootprint("(footprint \"x\" (pad"));

    // The library keeps them in ctrlBOARD's own format.
    const std::vector<Footprint> library = io::readLibrary(io::writeLibrary({footprint}));
    REQUIRE(library.size() == 1);
    REQUIRE(library[0].pads[3].drill == fromMm(1));
}

TEST_CASE("Bill of materials groups equal parts and placement lists surface-mount parts") {
    Board board;
    for (int i = 1; i <= 11; ++i) {
        board.footprints.push_back(test::chip("R" + std::to_string(i), i * 3, 5));
        board.footprints.back().value = i <= 10 ? "10k" : "4k7, 1%";
    }
    board.footprints[1].doNotPlace = true;  // R2
    board.footprints[2].rotation = 90;      // R3

    const std::string bom = io::bomCsv(board);
    REQUIRE(bom.find("1,9,R1 R3 R4 R5 R6 R7 R8 R9 R10,10k,R_0603,,,,,,,\n") != std::string::npos);
    REQUIRE(bom.find("2,1,R11,\"4k7, 1%\",R_0603,,,,,,,\n") != std::string::npos);
    REQUIRE(bom.find("3,1,R2,10k,R_0603,,,,,,,DNP\n") != std::string::npos);

    const std::string placement = io::placementCsv(board);
    REQUIRE(placement.find("R3,10k,R_0603,9,5,90,front\n") != std::string::npos);
    REQUIRE(placement.find("R2,") == std::string::npos);
}

TEST_CASE("The picture of a board is an SVG with its layers") {
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(10));
    board.footprints = {test::chip("R1", 5, 5), test::chip("R2", 15, 5)};
    test::connect(board, "A", "R1", "2");
    test::connect(board, "A", "R2", "1");
    const std::string svg = io::renderSvg(board);
    REQUIRE(svg.rfind("<svg", 0) == 0);
    REQUIRE(svg.find("id=\"F.Cu\"") != std::string::npos);
    REQUIRE(svg.find("id=\"airwires\"") != std::string::npos);
    REQUIRE(svg.find(">R1<") != std::string::npos);
}

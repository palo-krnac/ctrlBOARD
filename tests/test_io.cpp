#include <catch2/catch_test_macros.hpp>

#include "ctrlboard/core/StrokeFont.h"
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "ctrlboard/io/BoardFile.h"
#include <algorithm>
#include "ctrlboard/io/Fabrication.h"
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

TEST_CASE("A KiCad footprint brings its silkscreen, outline, courtyard and texts", "[io][layers]") {
    const std::string kicad = R"((footprint "R_0603_1608Metric" (layer "F.Cu")
      (property "Reference" "REF**" (at 0 -1.43) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))
      (property "Value" "R_0603" (at 0 1.43) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))
      (property "Datasheet" "" (at 0 0) (layer "F.Fab") (hide yes) (effects (font (size 1 1))))
      (fp_line (start -0.237258 -0.5225) (end 0.237258 -0.5225) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))
      (fp_rect (start -1.48 -0.73) (end 1.48 0.73) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))
      (fp_circle (center 0 0) (end 0.5 0) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))
      (fp_arc (start -1 0) (mid 0 -1) (end 1 0) (stroke (width 0.1) (type solid)) (layer "B.SilkS"))
      (fp_poly (pts (xy 0 0) (xy 1 0) (xy 1 1)) (stroke (width 0) (type solid)) (fill solid) (layer "F.Fab"))
      (fp_line (start 0 0) (end 1 1) (stroke (width 0.2) (type solid)) (layer "F.Cu"))
      (fp_text user "${REFERENCE}" (at 0 0) (layer "F.Fab") (effects (font (size 0.4 0.4) (thickness 0.06))))
      (pad "1" smd roundrect (at -0.825 0) (size 0.8 0.95) (layers "F.Cu" "F.Paste" "F.Mask"))
      (pad "2" smd roundrect (at 0.825 0) (size 0.8 0.95) (layers "F.Cu" "F.Paste" "F.Mask"))))";
    const Footprint footprint = io::importKicadFootprint(kicad);
    REQUIRE(footprint.pads.size() == 2);
    int lines = 0, circles = 0, polygons = 0, texts = 0, back = 0, courtyard = 0;
    for (const FootprintGraphic& g : footprint.graphics) {
        lines += g.kind == FootprintGraphic::Kind::Line;
        circles += g.kind == FootprintGraphic::Kind::Circle;
        polygons += g.kind == FootprintGraphic::Kind::Polygon;
        texts += g.kind == FootprintGraphic::Kind::Text;
        back += g.back;
        courtyard += g.layer == DrawLayer::Courtyard;
    }
    REQUIRE(circles == 1);
    REQUIRE(polygons == 2);   // the courtyard rectangle and the filled polygon
    REQUIRE(texts == 3);      // reference, value and the user text; the hidden datasheet is left out
    REQUIRE(courtyard == 1);
    REQUIRE(lines >= 1 + 4);  // one silkscreen line and the arc as chords; the copper line is left out
    REQUIRE(back >= 4);       // the arc is on the back silkscreen
    REQUIRE(hasSilkReference(footprint));
    // Y points up here: the reference above the part in KiCad stays above it.
    const auto reference = std::find_if(footprint.graphics.begin(), footprint.graphics.end(),
                                        [](const FootprintGraphic& g) { return g.text == "${REFERENCE}" && g.layer == DrawLayer::Silkscreen; });
    REQUIRE(reference != footprint.graphics.end());
    REQUIRE(reference->a.y == fromMm(1.43));

    // The drawings survive a board file, show in the picture and go to the silkscreen Gerber.
    Board board;
    board.setRectangularOutline(fromMm(10), fromMm(10));
    Footprint placed = footprint;
    placed.reference = "R7";
    placed.position = {fromMm(5), fromMm(5)};
    board.footprints.push_back(placed);
    const Board again = io::readBoard(io::writeBoard(board));
    REQUIRE(again.footprints[0].graphics.size() == footprint.graphics.size());
    const std::string svg = io::renderSvg(again);
    REQUIRE(svg.find("class=\"F.SilkS\"") != std::string::npos);
    REQUIRE(svg.find("class=\"F.CrtYd\"") != std::string::npos);
    REQUIRE(svg.find(">R7</text>") != std::string::npos);
    const auto files = io::fabricationFiles(again, "t");
    REQUIRE(files.count("t-F_SilkS.gbr") == 1);
    REQUIRE(files.count("t-B_SilkS.gbr") == 1);
}

TEST_CASE("Texts are drawn with strokes of a pen") {
    // One capital I: three strokes, as tall as asked for, centred where asked.
    const std::vector<std::pair<Point, Point>> letter = textStrokes("I", {fromMm(10), fromMm(5)}, fromMm(3));
    REQUIRE(letter.size() == 3);
    Coord minY = letter[0].first.y, maxY = minY, minX = letter[0].first.x, maxX = minX;
    const auto bounds = [&](const std::vector<std::pair<Point, Point>>& strokes) {
        minY = minX = std::numeric_limits<Coord>::max();
        maxY = maxX = std::numeric_limits<Coord>::min();
        for (const auto& [a, b] : strokes) {
            for (Point p : {a, b}) {
                minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
                minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
            }
        }
    };
    bounds(letter);
    REQUIRE(maxY - minY == fromMm(3));
    REQUIRE((minY + maxY) / 2 == fromMm(5));
    REQUIRE((minX + maxX) / 2 == fromMm(10));

    // The width grows with the letters; a text turned by 90 degrees stands upright.
    REQUIRE(textWidth("R1", fromMm(1)) < textWidth("R10", fromMm(1)));
    REQUIRE(textWidth("", fromMm(1)) == 0);
    bounds(textStrokes("R10", {0, 0}, fromMm(1), 90));
    REQUIRE(std::abs((maxX - minX) - fromMm(1)) <= 2);
    REQUIRE(std::abs((maxY - minY) - textWidth("R10", fromMm(1))) <= 2);  // rounded to whole nanometres
    // Mirrored, the L has its foot on the left.
    const auto foot = [&](bool mirrored) {
        Coord low = 0;
        for (const auto& [a, b] : textStrokes("L", {0, 0}, fromMm(6), 0, mirrored)) {
            if (a.y == b.y) low = a.x + b.x;  // the level stroke
        }
        return low;
    };
    REQUIRE(foot(false) == -foot(true));
    // Accented letters and signs are there; an unknown letter is a box, not a hole.
    REQUIRE(textStrokes("\xC4\x8D", {0, 0}, fromMm(1)).size() > textStrokes("c", {0, 0}, fromMm(1)).size());
    REQUIRE(textStrokes("\xCE\xA9", {0, 0}, fromMm(1)).size() > 5);
    REQUIRE(textStrokes("\xE4\xB8\xAD", {0, 0}, fromMm(1)).size() == 4);

    // The reference of a part is written on the silkscreen layer of the Gerber files and in the 3D view.
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(10));
    Footprint part = test::chip("R7", 10, 5);
    FootprintGraphic reference;
    reference.kind = FootprintGraphic::Kind::Text;
    reference.layer = DrawLayer::Silkscreen;
    reference.text = "${REFERENCE}";
    reference.a = {0, fromMm(1.5)};
    reference.size = fromMm(1);
    part.graphics.push_back(reference);
    board.footprints.push_back(part);
    const std::vector<PlacedGraphic> placed = placedGraphics(board);
    REQUIRE(placed.size() == 1);
    REQUIRE(placedTextStrokes(placed[0]).size() == textStrokes("R7", {0, 0}, fromMm(1)).size());
    REQUIRE(textPenWidth(reference) == fromMm(0.15));
    const std::map<std::string, std::string> files = io::fabricationFiles(board, "t");
    REQUIRE(files.count("t-F_SilkS.gbr") == 1);
    REQUIRE(files.count("t-B_SilkS.gbr") == 0);
    // On the back it goes to the other file.
    board.footprints[0].side = Side::Back;
    REQUIRE(io::fabricationFiles(board, "t").count("t-B_SilkS.gbr") == 1);
}

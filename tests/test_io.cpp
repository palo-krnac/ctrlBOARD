#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <random>
#include <cstring>
#include <fstream>
#include <map>

#include <filesystem>

#include "ctrlboard/drc/Drc.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/core/Checked.h"
#include "ctrlboard/core/StrokeFont.h"
#include "ctrlboard/io/ModelFile.h"
#include "ctrlboard/io/Stl.h"
#include "ctrlboard/core/BasicLibrary.h"
#include "ctrlboard/io/Simulation.h"
#include "ctrlboard/io/Specctra.h"
#include "ctrlboard/io/Outputs.h"
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/GerberView.h"
#include <algorithm>
#include "ctrlboard/io/Fabrication.h"
#include "ctrlboard/io/EagleImport.h"
#include "ctrlboard/io/AltiumImport.h"
#include "ctrlboard/io/KicadImport.h"
#include "ctrlboard/io/Outputs.h"
#include "helpers.h"

using namespace ctrlboard::core;
using namespace ctrlboard;

namespace {
std::string many(const std::string& what, int times) {
    std::string text;
    for (int i = 0; i < times; ++i) text += what;
    return text;
}
}  // namespace

TEST_CASE("Damaged files are refused, whatever is in them") {
    const int deep = 200'000;
    Board board;
    CHECK_THROWS(io::importKicadBoard("(kicad_pcb " + many("(a ", deep), board));
    CHECK_THROWS(io::importKicadSymbols("(kicad_symbol_lib " + many("(a ", deep) + many(")", deep) + ")"));
    CHECK_THROWS(io::readKicadNetlist("(export " + many("(a ", deep)));
    CHECK_THROWS(io::importEagleBoard("<?xml version=\"1.0\"?><eagle>" + many("<a>", deep), board));
    CHECK_THROWS(io::applySpecctraSession(board, "(session " + many("(a ", deep)));
    CHECK_THROWS(io::readBoard("{\"format\":\"ctrlBOARD\",\"x\":" + many("[", deep) + many("]", deep) + "}"));
    (void)io::readGerber("%AMX*1,1," + many("(", deep) + "1" + many(")", deep) + ",0,0*%\n%FSLAX24Y24*%%MOMM*%%ADD10X*%D10*X0Y0D03*M02*");
    // A number no board has: kept at the furthest place there is, so that nothing counted from it goes over.
    Board far;
    far.setRectangularOutline(fromMm(10), fromMm(10));
    far.addNet("A");
    far.tracks.push_back({1, 0, {9'000'000'000'000'000'000, 0}, {-9'000'000'000'000'000'000, 5}, fromMm(0.2)});
    const Board read = io::readBoard(io::writeBoard(far));
    CHECK(read.tracks[0].a.x == kFurthest);
    CHECK(read.tracks[0].b.x == -kFurthest);
    CHECK(fromMm(1e300) == kFurthest);
    CHECK(fromMm(std::nan("")) == 0);
    // An Altium file whose header is not one.
    std::string altium = "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1" + std::string(4000, '\xff');
    CHECK(io::readCompoundFile(altium).empty());
    // The simulator's answer that promises more than it holds.
    CHECK_NOTHROW(io::parseSpiceRaw("Plotname:\nNo. Variables: 99999999999\nNo. Points: 1\nVariables:\n\t0\ttime\ttime\nValues:\n 0\t1.0\n"));
}

TEST_CASE("Pads that are no box come from KiCad with their outline") {
    const Footprint footprint = io::importKicadFootprint(R"((footprint "Shapes" (layer "F.Cu")
      (pad "1" smd roundrect (at 0 0) (size 2 1) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0) (chamfer_ratio 0.25) (chamfer top_left))
      (pad "2" smd trapezoid (at 5 0) (size 2 1) (rect_delta 0 0.5) (layers "F.Cu"))
      (pad "3" smd custom (at 10 0) (size 0.5 0.5) (layers "F.Cu") (options (clearance outline) (anchor rect))
        (primitives (gr_poly (pts (xy -1 -1) (xy 1 -1) (xy 0 1)) (width 0) (fill yes))))
      (pad "4" smd rect (at 15 0) (size 2 1) (layers "B.Cu" "B.Paste" "B.Mask"))
    ))");
    REQUIRE(footprint.pads.size() == 4);
    // The cut corner is the upper left: KiCad's top is up here.
    const Pad& cut = footprint.pads[0];
    REQUIRE(cut.shape == PadShape::Polygon);
    REQUIRE(cut.outline.size() == 5);
    REQUIRE(std::find(cut.outline.begin(), cut.outline.end(), Point{-fromMm(1), fromMm(0.5)}) == cut.outline.end());
    REQUIRE(std::find(cut.outline.begin(), cut.outline.end(), Point{-fromMm(0.75), fromMm(0.5)}) != cut.outline.end());
    REQUIRE(std::find(cut.outline.begin(), cut.outline.end(), Point{fromMm(1), fromMm(0.5)}) != cut.outline.end());
    REQUIRE(footprint.pads[1].shape == PadShape::Polygon);
    REQUIRE(footprint.pads[1].outline.size() == 4);
    REQUIRE(footprint.pads[2].shape == PadShape::Polygon);
    REQUIRE(footprint.pads[2].width == fromMm(2));  // the box around the triangle
    REQUIRE(std::find(footprint.pads[2].outline.begin(), footprint.pads[2].outline.end(), Point{0, -fromMm(1)}) != footprint.pads[2].outline.end());
    REQUIRE(footprint.pads[3].opposite);  // on the far side of its footprint: kept

    // The file keeps them, and the factory gets the outline and the far pad on the other side.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    Footprint placed = footprint;
    placed.reference = "J1";
    placed.position = {fromMm(5), fromMm(10)};
    board.footprints.push_back(placed);
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.footprints[0].pads[0].outline == cut.outline);
    REQUIRE(loaded.footprints[0].pads[3].opposite);
    const std::map<std::string, std::string> files = io::fabricationFiles(loaded, "shapes");
    const std::string& front = files.at("shapes-F_Cu.gbr");
    const std::string& back = files.at("shapes-B_Cu.gbr");
    REQUIRE(front.find("G36*") != std::string::npos);   // outlines as filled regions
    REQUIRE(back.find("X20000000Y10000000D03*") != std::string::npos);
    REQUIRE(front.find("X20000000Y10000000D03*") == std::string::npos);
    REQUIRE(files.at("shapes-B_Mask.gbr").find("X20000000Y10000000D03*") != std::string::npos);
}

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
    int lines = 0, arcs = 0, circles = 0, polygons = 0, texts = 0, back = 0, courtyard = 0;
    for (const FootprintGraphic& g : footprint.graphics) {
        lines += g.kind == FootprintGraphic::Kind::Line;
        arcs += g.kind == FootprintGraphic::Kind::Arc;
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
    REQUIRE(lines == 1);      // the silkscreen line; the copper line is left out
    REQUIRE(arcs == 1);       // the arc stays one drawing
    REQUIRE(back == 1);       // it is on the back silkscreen
    {
        // Half a circle around the middle, through the point above it (Y up here).
        const auto arc = std::find_if(footprint.graphics.begin(), footprint.graphics.end(), [](const FootprintGraphic& g) { return g.kind == FootprintGraphic::Kind::Arc; });
        REQUIRE(arc->a == Point{fromMm(-1), 0});
        REQUIRE(arc->b == Point{fromMm(1), 0});
        REQUIRE(arcMiddle(arc->a, arc->b, arc->radius) == Point{0, fromMm(1)});
        Point centre;
        Coord radius = 0;
        REQUIRE(arcCentre(*arc, centre, radius));
        REQUIRE(centre == Point{0, 0});
        REQUIRE(radius == fromMm(1));
        const std::vector<Point> path = graphicPath(*arc);
        REQUIRE(path.size() > 8);
        for (Point p : path) {
            REQUIRE(std::abs(std::hypot(static_cast<double>(p.x), static_cast<double>(p.y)) - 1e6) < 2);
            REQUIRE(p.y >= 0);
        }
        // It survives a library file as one drawing.
        const Footprint again = io::readBoard(io::writeBoard([&] { Board b; b.footprints = {footprint}; return b; }())).footprints[0];
        const auto kept = std::find_if(again.graphics.begin(), again.graphics.end(), [](const FootprintGraphic& g) { return g.kind == FootprintGraphic::Kind::Arc; });
        REQUIRE(kept != again.graphics.end());
        REQUIRE(kept->a == arc->a);
        REQUIRE(kept->b == arc->b);
        REQUIRE(kept->radius == arc->radius);
        // The old way of writing an arc (centre, first point, angle) gives the same kind of drawing;
        // one that goes all the way round has no two ends and stays short lines.
        const Footprint old = io::importKicadFootprint(R"((footprint "old" (layer "F.Cu")
          (fp_arc (start 0 0) (end 1 0) (angle 90) (layer "F.SilkS") (width 0.1))
          (fp_arc (start 5 0) (end 6 0) (angle 360) (layer "F.SilkS") (width 0.1))))");
        int oldArcs = 0, oldLines = 0;
        for (const FootprintGraphic& g : old.graphics) {
            oldArcs += g.kind == FootprintGraphic::Kind::Arc;
            oldLines += g.kind == FootprintGraphic::Kind::Line;
            Point c;
            Coord r = 0;
            if (arcCentre(g, c, r)) {
                REQUIRE(std::abs(c.x) < 100);
                REQUIRE(std::abs(c.y) < 100);
                REQUIRE(std::abs(r - fromMm(1)) < 100);
            }
        }
        REQUIRE(oldArcs == 1);
        REQUIRE(oldLines >= 4);
    }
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
    REQUIRE(svg.find(">R7</title>") != std::string::npos);
    const auto files = io::fabricationFiles(again, "t");
    REQUIRE(files.count("t-F_SilkS.gbr") == 1);
    REQUIRE(files.count("t-B_SilkS.gbr") == 1);
    // The arc is drawn as a curve in the picture and goes to the drawing for other programs.
    REQUIRE(svg.find("<polyline class=\"B.SilkS\"") != std::string::npos);
    REQUIRE(io::boardDxf(again).find("B.SilkS") != std::string::npos);
    // To the factory it goes as one arc: from (4, 5) over the top to (6, 5), clockwise around (5, 5).
    const std::string backSilk = files.at("t-B_SilkS.gbr");
    REQUIRE(backSilk.find("G75*") != std::string::npos);
    REQUIRE(backSilk.find("X4000000Y5000000D02*\nG02*\nX6000000Y5000000I1000000J0D01*\nG01*") != std::string::npos);
    // Read backSilk, every point of it lies 1 mm from the middle and none below it.
    const io::GerberImage read = io::readGerber(backSilk);
    REQUIRE(read.notUnderstood == 0);
    REQUIRE(read.strokes.size() > 8);
    for (const io::GerberImage::Stroke& stroke : read.strokes) {
        for (Point p : {stroke.a, stroke.b}) {
            REQUIRE(std::abs(std::hypot(toMm(p.x) - 5.0, toMm(p.y) - 5.0) - 1.0) < 0.001);
            REQUIRE(p.y >= fromMm(5) - 1000);
        }
    }
    // A true arc in DXF too: counter-clockwise from 0 to 180 degrees around (5, 5), radius 1.
    const std::string dxf = io::boardDxf(again);
    REQUIRE(dxf.find("0\nARC\n8\nB.SilkS\n10\n5") != std::string::npos);
    REQUIRE(dxf.find("50\n0.000000\n51\n180.000000\n") != std::string::npos);
    // Turned a quarter the other way round and counter-clockwise: the same rule holds.
    Point centre;
    Coord radius = 0;
    bool clockwise = true;
    REQUIRE(arcOfPath({{0, 0}, {fromMm(1), fromMm(-1)}, {fromMm(2), 0}}, centre, radius, clockwise));
    REQUIRE(centre == Point{fromMm(1), 0});
    REQUIRE(radius == fromMm(1));
    REQUIRE_FALSE(clockwise);
    REQUIRE_FALSE(arcOfPath({{0, 0}, {fromMm(1), 0}, {fromMm(2), 0}}, centre, radius, clockwise));
    REQUIRE_FALSE(arcOfPath({{0, 0}, {fromMm(2), 0}}, centre, radius, clockwise));
}

TEST_CASE("Texts are drawn with strokes of a pen") {
    // One capital I: one stroke, as tall as asked for, centred where asked.
    const std::vector<std::pair<Point, Point>> letter = textStrokes("I", {fromMm(10), fromMm(5)}, fromMm(3));
    REQUIRE(letter.size() == 1);
    Coord minY = 0, maxY = 0, minX = 0, maxX = 0;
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
    REQUIRE(std::abs((maxY - minY) - fromMm(3)) <= fromMm(0.03));   // as tall as the capital H, within a hundredth
    REQUIRE(std::abs((minY + maxY) / 2 - fromMm(5)) <= fromMm(0.02));
    REQUIRE(std::abs((minX + maxX) / 2 - fromMm(10)) <= 1);

    // The width grows with the letters; a text turned by 90 degrees stands upright.
    REQUIRE(textWidth("R1", fromMm(1)) < textWidth("R10", fromMm(1)));
    REQUIRE(textWidth("", fromMm(1)) == 0);
    bounds(textStrokes("R10", {0, 0}, fromMm(1), 90));
    REQUIRE(std::abs((maxY - minY) - textWidth("R10", fromMm(1))) <= 2);  // rounded to whole nanometres
    REQUIRE(maxX - minX <= fromMm(1.02));
    // Mirrored, the L has its foot on the left.
    const auto foot = [&](bool mirrored) {
        Coord low = 0;
        for (const auto& [a, b] : textStrokes("L", {0, 0}, fromMm(6), 0, mirrored)) {
            if (a.y == b.y && a.x != b.x) low = a.x + b.x;  // the level stroke
        }
        return low;
    };
    REQUIRE(foot(false) != 0);
    REQUIRE(std::abs(foot(false) + foot(true)) <= 2);
    // Every letter of the languages of the program, and the signs of electronics, are there; an unknown
    // letter is a box, not a hole.
    REQUIRE(textStrokes("\xC4\x8D", {0, 0}, fromMm(1)).size() > textStrokes("c", {0, 0}, fromMm(1)).size());   // č
    REQUIRE(textStrokes("\xCE\xA9", {0, 0}, fromMm(1)).size() > 5);                                              // Ω
    REQUIRE(textStrokes("\xE4\xB8\xAD", {0, 0}, fromMm(1)).size() == 4);                                        // 中: a box
    const auto letters = [](const std::string& text) {
        std::size_t n = 0;
        for (char c : text) n += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
        return n;
    };
    for (const StrokeFace face : {StrokeFace::Osifont, StrokeFace::Newstroke}) {
        INFO(static_cast<int>(face));
        const std::string all = "\xC3\xA1\xC3\xA4\xC4\x8D\xC4\x8F\xC3\xA9\xC3\xAD\xC4\xBA\xC4\xBE\xC5\x88\xC3\xB3\xC3\xB4\xC5\x95\xC5\xA1\xC5\xA5\xC3\xBA\xC3\xBD\xC5\xBE"
                                "\xC5\x99\xC5\xAF\xC4\x85\xC4\x99\xC5\x82\xC3\x9F\xD1\x97\xD2\x91\xCE\xA9\xC2\xB5\xC2\xB1\xC2\xB0\xE2\x89\xA4\xE2\x86\x92";
        const EmText em = emText(all, face);
        REQUIRE(em.width > 0);
        // No letter is a box: a box is five points, the same in every one; count the letters that drew something else.
        std::size_t boxes = 0;
        for (const auto& run : em.runs) boxes += run.size() == 5 && run.front() == run.back() && run[1].second == run[0].second && run[2].first == run[1].first;
        REQUIRE(boxes == 0);
        REQUIRE(letters(all) == 31);
        REQUIRE(capHeightEm(face) > 0.6);
        REQUIRE(capHeightEm(face) < 0.75);
    }
    // The two letterings stand as tall, so one may take the place of the other.
    REQUIRE(std::abs(capHeightEm(StrokeFace::Osifont) - capHeightEm(StrokeFace::Newstroke)) < 0.005);
    StrokeFace face = StrokeFace::Osifont;
    REQUIRE(strokeFaceNamed("KiCad", face));
    REQUIRE(face == StrokeFace::Newstroke);
    REQUIRE(strokeFaceNamed("osifont", face));
    REQUIRE(face == StrokeFace::Osifont);
    REQUIRE_FALSE(strokeFaceNamed("TGL 31034-1", face));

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

TEST_CASE("The title block of a KiCad schematic comes over with its comments and a paper of its own size") {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ctrlboard-kicad-titleblock";
    fs::remove_all(folder);
    fs::create_directories(folder);
    std::ofstream(folder / "t.kicad_sch") << R"((kicad_sch (version 20231120) (generator "eeschema") (uuid "root")
      (paper "User" 500 300)
      (title_block (title "Board") (date "2026-12-12") (rev "2") (company "inovaea")
        (comment 1 "Checked") (comment 4 "Fourth") (comment 9 "Last"))
      (lib_symbols))
    )";
    const ctrlboard::core::Schematic schematic = ctrlboard::io::importKicadSchematic((folder / "t.kicad_sch").string());
    CHECK(schematic.sheet.title == "Board");
    CHECK(schematic.sheet.company == "inovaea");
    CHECK(schematic.sheet.comments[0] == "Checked");
    CHECK(schematic.sheet.comments[3] == "Fourth");
    CHECK(schematic.sheet.comments[8] == "Last");
    CHECK(schematic.sheet.comments[1].empty());
    CHECK(schematic.sheet.paper == "User");
    CHECK(ctrlboard::core::sheetSize(schematic.sheet) == std::pair<double, double>{500, 300});
    std::ofstream(folder / "t.kicad_sch") << R"((kicad_sch (version 20231120) (generator "eeschema") (uuid "root") (paper "USLetter" portrait) (lib_symbols)))";
    const ctrlboard::core::Schematic letter = ctrlboard::io::importKicadSchematic((folder / "t.kicad_sch").string());
    CHECK(letter.sheet.paper == "Letter");
    CHECK(!letter.sheet.landscape);
    fs::remove_all(folder);
}

TEST_CASE("A KiCad 5 project comes over: its .sch sheets with the symbols of the cache library") {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ctrlboard-kicad5-project";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto write = [&](const char* name, const std::string& text) { std::ofstream(folder / name) << text; };
    // The cache: a resistor named as KiCad 5.1 writes it (Device_R for Device:R), a supply symbol, a chip named as KiCad 5.0 does.
    write("legacy.5-cache.lib", R"(EESchema-LIBRARY Version 2.4
#encoding utf-8
DEF Device_R R 0 0 N Y 1 F N
F0 "R" 80 0 50 V V C CNN
F1 "Device_R" 0 0 50 V V C CNN
F2 "" -70 0 50 V I C CNN
DRAW
S -40 -100 40 100 0 1 10 N
X ~ 1 0 150 50 D 50 50 1 1 P
X ~ 2 0 -150 50 U 50 50 1 1 P
ENDDRAW
ENDDEF
DEF power_GND #PWR 0 0 Y Y 1 F P
F0 "#PWR" 0 -250 50 H I C CNN
F1 "power_GND" 0 -150 50 H V C CNN
DRAW
P 6 0 1 0 0 0 0 -50 50 -50 0 -100 -50 -50 0 -50 N
X GND 1 0 0 0 D 50 50 1 1 W N
ENDDRAW
ENDDEF
DEF Chip:REG U 0 40 Y Y 1 F N
F0 "U" 0 200 50 H V C CNN
F1 "Chip:REG" 0 -200 50 H V C CNN
DRAW
S -200 100 200 -100 0 1 10 f
A 0 0 100 0 900 0 1 10 N 100 0 0 100
X IN 1 -300 0 100 R 50 50 1 1 I
X OUT 2 300 0 100 L 50 50 1 1 O
ENDDRAW
ENDDEF
#End Library
)");
    write("legacy.5.sch", R"(EESchema Schematic File Version 4
LIBS:legacy.5-cache
EELAYER 26 0
EELAYER END
$Descr A4 11693 8268
encoding utf-8
Sheet 1 2
Title "Legacy"
Date ""
Rev "3"
Comp ""
Comment1 "first"
$EndDescr
$Comp
L Device:R R1
U 1 1 5A000010
P 2000 2000
F 0 "R1" V 1950 2000 50  0000 C CNN
F 1 "10k" V 2050 2000 50  0000 C CNN
F 2 "Resistor_SMD:R_0603" V 2000 2000 50  0001 C CNN
F 3 "" H 2000 2000 50  0001 C CNN
F 4 "RC0603" H 2000 2000 50  0001 C CNN "MPN"
	1    2000 2000
	0    -1   -1   0
$EndComp
$Comp
L power:GND #PWR01
U 1 1 5A000011
P 3500 3000
F 0 "#PWR01" H 3500 2750 50  0001 C CNN
F 1 "GND" H 3505 2827 50  0000 C CNN
	1    3500 3000
	1    0    0    -1
$EndComp
Wire Wire Line
	1700 2000 1850 2000
Wire Wire Line
	2150 2000 2400 2000
Wire Wire Line
	2000 1500 3000 1500
Text Label 1700 2000 2    50   ~ 0
IN
Text Label 2000 1500 0    50   ~ 0
IN
Text GLabel 2400 2000 0    50   Output ~ 0
MID
NoConn ~ 3500 3000
Text Notes 1000 4000 0    60   ~ 0
A note\nin two lines
$Sheet
S 3000 1300 600  500
U 5A000001
F0 "regulator" 60
F1 "sub.sch" 60
F2 "IN" I L 3000 1500 60
$EndSheet
$EndSCHEMATC
)");
    write("sub.sch", R"(EESchema Schematic File Version 4
EELAYER 26 0
EELAYER END
$Descr A4 11693 8268
$EndDescr
$Comp
L Chip:REG U?
U 1 1 5B000007
P 1300 1000
AR Path="/5A000001/5B000007" Ref="U7"  Part="1"
F 0 "U?" H 1300 1200 50  0000 C CNN
F 1 "REG" H 1300 800 50  0000 C CNN
	1    1300 1000
	1    0    0    -1
$EndComp
Text HLabel 1000 1000 2    50   Input ~ 0
IN
Text GLabel 1600 1000 0    50   Output ~ 0
MID
$EndSCHEMATC
)");
    write("legacy.5.pro", "update=22/05/2018\n");
    io::KicadProjectReport report;
    Board board = io::importKicadProject((folder / "legacy.5.pro").string(), &report);
    const Schematic& top = board.schematic;
    CHECK(report.sheets == 2);
    CHECK(top.sheet.paper == "A4");
    CHECK(top.sheet.title == "Legacy");
    CHECK(top.sheet.revision == "3");
    CHECK(top.sheet.comments[0] == "first");
    REQUIRE(top.boxes.size() == 1);
    CHECK(top.boxes[0].name == "regulator");
    REQUIRE(top.boxes[0].pins.size() == 1);
    CHECK(top.boxes[0].pins[0].at == Point{fromMm(76.2), -fromMm(38.1)});
    const int r1 = top.findSymbol("R1");
    REQUIRE(r1 >= 0);
    CHECK(top.symbols[r1].value == "10k");
    CHECK(top.symbols[r1].footprint == "R_0603");
    CHECK(top.symbols[r1].rotation == 90);
    CHECK(top.symbols[r1].position == Point{fromMm(50.8), -fromMm(50.8)});
    REQUIRE(top.children.size() == 1);
    CHECK(top.children[0].findSymbol("U7") >= 0);  // the reference of this use of the sheet (AR), not "U?"
    // The chip's arc comes over as an arc of a quarter circle.
    const int u7 = top.children[0].findSymbol("U7");
    REQUIRE(u7 >= 0);
    CHECK(std::any_of(top.children[0].symbols[u7].symbol.graphics.begin(), top.children[0].symbols[u7].symbol.graphics.end(),
                      [](const SymbolGraphic& g) { return g.kind == SymbolGraphic::Kind::Arc; }));
    REQUIRE(top.texts.size() == 1);
    CHECK(top.texts[0].text == "A note\nin two lines");
    CHECK(top.noConnects.size() == 1);

    const SchConnectivity nets = findSchematicNets(top);
    const auto netOf = [&](const std::string& reference, const std::string& pin) {
        for (const SchNet& net : nets.nets) {
            for (const auto& [r, p] : net.pins) {
                if (r == reference && p == pin) return net.name;
            }
        }
        return std::string("?");
    };
    CHECK(netOf("R1", "1") == "IN");   // turned by 90°: pin 1 on the left
    CHECK(netOf("R1", "2") == "MID");
    CHECK(netOf("U7", "1") == "IN");   // into the sheet through its pin and the hierarchical label
    CHECK(netOf("U7", "2") == "MID");  // a global label is known on every sheet
    CHECK(io::schematicNetlist(top).components.size() == 2);
}

TEST_CASE("A board outline drawn in a footprint, with curves, or with arcs of KiCad 5 is read") {
    // A 20 x 10 mm board: its outline drawn inside a footprint turned by 90°, one side a Bézier curve; an
    // old-style arc (centre, start, angle) rounds a corner of the second board.
    const std::string turned = R"((kicad_pcb (version 20240108)
      (footprint "Outline" (layer "F.Cu") (at 100 100 90)
        (fp_line (start -10 -5) (end 10 -5) (layer "Edge.Cuts"))
        (fp_line (start 10 -5) (end 10 5) (layer "Edge.Cuts"))
        (fp_curve (pts (xy 10 5) (xy 3 6) (xy -3 6) (xy -10 5)) (layer "Edge.Cuts"))
        (fp_line (start -10 5) (end -10 -5) (layer "Edge.Cuts")))))";
    Board board;
    io::KicadProjectReport report;
    io::importKicadBoard(turned, board, &report);
    REQUIRE(board.outline.size() >= 4);
    Coord minX = board.outline[0].x, maxX = minX, minY = board.outline[0].y, maxY = minY;
    for (Point p : board.outline) minX = std::min(minX, p.x), maxX = std::max(maxX, p.x), minY = std::min(minY, p.y), maxY = std::max(maxY, p.y);
    // Turned by 90°: 10 mm wide (plus the bulge of the curve) and 20 mm high.
    CHECK(std::abs(toMm(maxY - minY) - 20) < 0.01);
    CHECK(toMm(maxX - minX) > 10.5);
    CHECK(toMm(maxX - minX) < 10.8);

    const std::string rounded = R"((kicad_pcb (version 20171130)
      (gr_line (start 0 0) (end 18 0) (layer Edge.Cuts) (width 0.1))
      (gr_arc (start 18 2) (end 18 0) (angle 90) (layer Edge.Cuts) (width 0.1))
      (gr_line (start 20 2) (end 20 10) (layer Edge.Cuts) (width 0.1))
      (gr_line (start 20 10) (end 0 10) (layer Edge.Cuts) (width 0.1))
      (gr_line (start 0 10) (end 0 0) (layer Edge.Cuts) (width 0.1))))";
    Board second;
    io::KicadProjectReport second_report;
    io::importKicadBoard(rounded, second, &second_report);
    CHECK(second.outline.size() > 5);
    CHECK(std::none_of(second_report.notes.begin(), second_report.notes.end(), [](const std::string& n) { return n.find("outline") != std::string::npos; }));
}

TEST_CASE("A missing sheet of a KiCad project stays empty, one that lies in itself is refused") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "ctrlboard-missing-sheet";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const auto sheet = [](const std::string& file) {
        return "(kicad_sch (version 20231120) (generator \"x\") (paper \"A4\") (sheet (at 50 50) (size 20 20) (uuid \"1\") (property \"Sheetname\" \"below\") (property \"Sheetfile\" \"" +
               file + "\")))";
    };
    std::ofstream(folder / "a.kicad_sch") << sheet("gone.kicad_sch");
    io::KicadProjectReport report;
    const Schematic schematic = io::importKicadSchematic((folder / "a.kicad_sch").string(), &report);
    CHECK(schematic.boxes.size() == 1);
    CHECK(schematic.children.size() == 1);
    CHECK(std::any_of(report.notes.begin(), report.notes.end(), [](const std::string& note) { return note.find("gone.kicad_sch") != std::string::npos; }));
    std::ofstream(folder / "b.kicad_sch") << sheet("c.kicad_sch");
    std::ofstream(folder / "c.kicad_sch") << sheet("b.kicad_sch");
    CHECK_THROWS(io::importKicadSchematic((folder / "b.kicad_sch").string()));
    std::filesystem::remove_all(folder);
}

TEST_CASE("A whole KiCad project comes over: the schematic with its sheets and the board") {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ctrlboard-kicad-project";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto write = [&](const char* name, const std::string& text) { std::ofstream(folder / name) << text; };
    const std::string symbols = R"((lib_symbols
      (symbol "Device:R" (property "Reference" "R" (at 0 0 0)) (property "Value" "R" (at 0 0 0))
        (symbol "R_0_1" (rectangle (start -1.016 -2.54) (end 1.016 2.54)))
        (symbol "R_1_1" (pin passive line (at 0 3.81 270) (length 1.27) (name "~") (number "1"))
                        (pin passive line (at 0 -3.81 90) (length 1.27) (name "~") (number "2"))))
      (symbol "Chip:REG" (property "Reference" "U" (at 0 0 0)) (property "Value" "REG" (at 0 0 0))
        (symbol "REG_1_1" (rectangle (start -5.08 -5.08) (end 5.08 5.08))
          (pin input line (at -7.62 2.54 0) (length 2.54) (name "IN") (number "1"))
          (pin output line (at 7.62 2.54 180) (length 2.54) (name "OUT") (number "3"))
          (pin power_in line (at 0 -7.62 90) (length 2.54) (hide yes) (name "GND") (number "2"))))
      (symbol "power:GND" (power) (property "Reference" "#PWR" (at 0 0 0)) (property "Value" "GND" (at 0 0 0))
        (symbol "GND_1_1" (pin power_in line (at 0 0 270) (length 0) (name "GND") (number "1"))))
      (symbol "power:PWR_FLAG" (power) (property "Reference" "#FLG" (at 0 0 0)) (property "Value" "PWR_FLAG" (at 0 0 0))
        (symbol "PWR_FLAG_1_1" (pin power_out line (at 0 0 90) (length 0) (name "pwr") (number "1")))))
    )";
    // The top sheet: R1 from the name IN down to a node, R2 mirrored from that node to ground,
    // the regulator in a sheet of its own; a wire crosses another with a junction on the crossing.
    write("demo.kicad_sch", R"((kicad_sch (version 20231120) (generator "eeschema") (uuid "root")
      (paper "A4") (title_block (title "Demo") (rev "2")) )" + symbols + R"(
      (symbol (lib_id "Device:R") (at 50.8 50.8 0) (unit 1) (dnp no) (uuid "r1")
        (property "Reference" "R?" (at 53 50 0)) (property "Value" "10k" (at 53 52 0)) (property "Footprint" "Resistor_SMD:R_0603" (at 0 0 0) (hide yes))
        (property "MPN" "RC0603" (at 0 0 0) (hide yes))
        (instances (project "demo" (path "/root" (reference "R1") (unit 1)))))
      (symbol (lib_id "Device:R") (at 50.8 63.5 0) (mirror x) (unit 1) (uuid "r2")
        (property "Reference" "R2" (at 53 63 0)) (property "Value" "4k7" (at 53 65 0)) (property "Footprint" "Resistor_SMD:R_0603" (at 0 0 0)))
      (symbol (lib_id "power:GND") (at 50.8 69.85 0) (unit 1) (uuid "g1") (property "Reference" "#PWR01" (at 0 0 0)) (property "Value" "GND" (at 0 0 0)))
      (symbol (lib_id "power:PWR_FLAG") (at 40.64 45.72 0) (unit 1) (uuid "f1") (property "Reference" "#FLG01" (at 0 0 0)) (property "Value" "PWR_FLAG" (at 0 0 0)))
      (symbol (lib_id "power:PWR_FLAG") (at 50.8 67.31 0) (unit 1) (uuid "f2") (property "Reference" "#FLG02" (at 0 0 0)) (property "Value" "PWR_FLAG" (at 0 0 0)))
      (wire (pts (xy 40.64 45.72) (xy 50.8 45.72)))
      (wire (pts (xy 50.8 45.72) (xy 50.8 46.99)))
      (wire (pts (xy 50.8 54.61) (xy 50.8 59.69)))
      (wire (pts (xy 45.72 57.15) (xy 60.96 57.15)))
      (wire (pts (xy 50.8 67.31) (xy 50.8 69.85)))
      (junction (at 50.8 57.15))
      (label "IN" (at 45.72 45.72 0))
      (global_label "MID" (at 60.96 57.15 0))
      (global_label "MID" (at 45.72 57.15 180))
      (no_connect (at 10 10))
      (text "a note" (at 20 20 0) (effects (font (size 2 2))))
      (sheet (at 100 40) (size 30 20) (uuid "s1")
        (property "Sheetname" "regulator" (at 0 0 0)) (property "Sheetfile" "reg.kicad_sch" (at 0 0 0))
        (pin "VIN" input (at 100 45.72 180)))
      (wire (pts (xy 90 45.72) (xy 100 45.72)))
      (label "IN" (at 90 45.72 0))
    ))");
    write("reg.kicad_sch", R"((kicad_sch (version 20231120) (generator "eeschema") (uuid "child") (paper "A4") )" + symbols + R"(
      (symbol (lib_id "Chip:REG") (at 100 100 0) (unit 1) (uuid "u1")
        (property "Reference" "U?" (at 0 0 0)) (property "Value" "REG" (at 0 0 0)) (property "Footprint" "Package:SOT-23" (at 0 0 0))
        (instances (project "demo" (path "/root/s1" (reference "U7") (unit 1)))))
      (wire (pts (xy 85 97.46) (xy 92.38 97.46)))
      (hierarchical_label "VIN" (shape input) (at 85 97.46 180))
      (global_label "MID" (at 107.62 97.46 0))
      (polyline (pts (xy 60 60) (xy 80 60) (xy 80 70)) (stroke (width 0) (type dash)))
      (polyline (pts (xy 10 10) (xy 20 10) (xy 15 18) (xy 10 10)) (stroke (width 0) (type default)))
      (rectangle (start 70 80) (end 130 120) (stroke (width 0) (type default)) (fill (type none)))
      (circle (center 50 50) (radius 5) (stroke (width 0) (type default)) (fill (type none)))
      (text_box "Supply" (at 140 80 0) (size 20 10) (effects (font (size 1.27 1.27))))
      (image (at 50 150) (scale 2) (uuid "img") (data "iVBORw0KGgoAAAANSUhEUgAAAlgAAADI" "CAIAAAAAAAAAAAAAAElFTkQAAAAA"))
      (table (column_count 2) (border (external yes) (header yes)) (column_widths 30 20) (row_heights 5 5)
        (cells (table_cell "Rev" (at 150 150 0) (size 30 5) (effects (font (size 2 2))))
               (table_cell "Date" (at 180 150 0) (size 20 5))
               (table_cell "A" (at 150 155 0) (size 30 5))
               (table_cell "2026" (at 180 155 0) (size 20 5))))
      (bus_alias "CTRL" (members "EN" "PG"))
      (label "PWR{CTRL SYNC}" (at 200 200 0))
    ))");
    write("demo.kicad_pcb", R"((kicad_pcb (version 20221018) (generator "pcbnew") (general (thickness 1.2))
      (layers (0 "F.Cu" signal) (1 "In1.Cu" signal) (2 "In2.Cu" signal) (31 "B.Cu" signal) (44 "Edge.Cuts" user))
      (net 0 "") (net 1 "IN") (net 2 "MID") (net 3 "GND")
      (gr_line (start 100 100) (end 130 100) (layer "Edge.Cuts"))
      (gr_line (start 130 100) (end 130 120) (layer "Edge.Cuts"))
      (gr_line (start 130 120) (end 100 120) (layer "Edge.Cuts"))
      (gr_line (start 100 120) (end 100 100) (layer "Edge.Cuts"))
      (footprint "Resistor_SMD:R_0603" (layer "F.Cu") (at 110 110 90)
        (property "Reference" "R1" (at 0 -1.5 90) (layer "F.SilkS")) (property "Value" "10k" (at 0 1.5 90) (layer "F.Fab"))
        (pad "1" smd roundrect (at -0.8 0 90) (size 0.8 0.95) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.25) (net 1 "IN"))
        (pad "2" smd roundrect (at 0.8 0 90) (size 0.8 0.95) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.25) (net 2 "MID")))
      (footprint "Resistor_SMD:R_0603" (layer "B.Cu") (at 120 110)
        (property "Reference" "R2" (at 0 1.5 0) (layer "B.SilkS")) (property "Value" "4k7" (at 0 -1.5 0) (layer "B.Fab"))
        (fp_line (start -1.5 -0.7) (end 1.5 -0.7) (layer "B.CrtYd") (stroke (width 0.05) (type solid)))
        (pad "1" smd rect (at 0.8 0.5) (size 0.8 0.95) (layers "B.Cu" "B.Paste" "B.Mask") (net 3 "GND"))
        (pad "2" smd rect (at -0.8 0.5) (size 0.8 0.95) (layers "B.Cu" "B.Paste" "B.Mask") (net 2 "MID")))
      (gr_text "LOGO" (at 105 103 0) (layer "F.SilkS") (effects (font (size 1.5 1.5) (thickness 0.2))))
      (gr_text "LEFT" (at 105 106 0) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15)) (justify left bottom)))
      (gr_text "UNDER" (at 105 108 0) (layer "B.SilkS") (effects (font (size 1 1) (thickness 0.15)) (justify right mirror)))
      (gr_text "PRINTED" (at 105 110 0) (layer "F.SilkS") (effects (font (face "DejaVu Sans") (size 1 1.2) (thickness 0.15) (bold yes))))
      (gr_text "THROUGH" (at 105 110 0) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15)) (justify mirror)))
      (gr_line (start 101 101) (end 129 101) (layer "Dwgs.User") (stroke (width 0.1) (type solid)))
      (gr_rect (start 102 112) (end 106 116) (layer "User.1") (stroke (width 0.1) (type solid)))
      (gr_circle (center 126 104) (end 127 104) (layer "Edge.Cuts") (stroke (width 0.1) (type solid)))
      (gr_text "V1" (at 125 118 0) (layer "F.Cu") (effects (font (size 1 1) (thickness 0.2))))
      (gr_poly (pts (xy 126 102) (xy 129 102) (xy 129 105) (xy 126 105)) (layer "F.Cu") (stroke (width 0) (type solid)) (fill solid))
      (segment (start 110 109.2) (end 115 105) (width 0.3) (layer "F.Cu") (net 2))
      (via (at 115 105) (size 0.8) (drill 0.4) (layers "F.Cu" "B.Cu") (net 2))
      (via blind (at 120 104) (size 0.6) (drill 0.3) (layers "F.Cu" "In1.Cu") (net 2))
      (segment (start 115 105) (end 119.2 110.5) (width 0.3) (layer "B.Cu") (net 2))
      (zone (net 3) (net_name "GND") (layer "B.Cu") (connect_pads (clearance 0.3)) (min_thickness 0.2)
        (fill yes (mode hatch) (thermal_gap 0.4) (thermal_bridge_width 0.5) (hatch_thickness 0.6) (hatch_gap 0.9) (hatch_orientation 45))
        (polygon (pts (xy 100 100) (xy 130 100) (xy 130 120) (xy 100 120))))
      (zone (net 0) (net_name "") (layers "F&B.Cu") (keepout (tracks not_allowed) (vias not_allowed) (copperpour not_allowed))
        (polygon (pts (xy 125 115) (xy 129 115) (xy 129 119) (xy 125 119))))
      (zone (net 0) (net_name "") (layer "F.Cu") (keepout (tracks allowed) (vias not_allowed) (copperpour not_allowed))
        (polygon (pts (xy 101 115) (xy 104 115) (xy 104 119) (xy 101 119))))
      (zone (net 0) (net_name "") (layer "B.Cu") (keepout (tracks allowed) (vias allowed) (copperpour not_allowed) (footprints not_allowed))
        (polygon (pts (xy 105 115) (xy 108 115) (xy 108 119) (xy 105 119))))
      (zone (net 0) (net_name "") (layer "B.Cu") (keepout (tracks allowed) (vias allowed) (copperpour allowed))
        (polygon (pts (xy 109 115) (xy 112 115) (xy 112 119) (xy 109 119))))
    ))");

    io::KicadProjectReport report;
    Board board = io::importKicadProject((folder / "demo.kicad_pro").string(), &report);

    // The schematic.
    const Schematic& top = board.schematic;
    CHECK(report.sheets == 2);
    CHECK(top.sheet.paper == "A4");
    CHECK(top.sheet.title == "Demo");
    CHECK(top.sheet.revision == "2");
    REQUIRE(top.boxes.size() == 1);
    CHECK(top.boxes[0].name == "regulator");
    CHECK(top.boxes[0].pins.size() == 1);
    REQUIRE(top.children.size() == 1);
    const int r1 = top.findSymbol("R1"), r2 = top.findSymbol("R2");
    REQUIRE(r1 >= 0);  // the reference of this use of the sheet, not the "R?" of the symbol
    REQUIRE(r2 >= 0);
    CHECK(top.symbols[r1].value == "10k");
    CHECK(top.symbols[r1].footprint == "R_0603");
    CHECK(top.symbols[r1].fields.at("mpn") == "RC0603");
    CHECK(top.symbols[r1].position == Point{fromMm(50.8), -fromMm(50.8)});
    CHECK(top.symbols[r2].mirror);
    CHECK(top.symbols[r2].rotation == 180);
    CHECK(top.children[0].findSymbol("U7") >= 0);
    // Net names keep their kind, their shape and the way they run.
    {
        const auto named = [](const Schematic& sheet, const std::string& net, Coord x) -> const SchLabel* {
            for (const SchLabel& label : sheet.labels) {
                if (label.net == net && label.at.x == x) return &label;
            }
            return nullptr;
        };
        const SchLabel* left = named(top, "MID", fromMm(45.72));
        const SchLabel* right = named(top, "MID", fromMm(60.96));
        const SchLabel* plain = named(top, "IN", fromMm(45.72));
        const SchLabel* vin = named(top.children[0], "VIN", fromMm(85));
        REQUIRE(left);
        REQUIRE(right);
        REQUIRE(plain);
        REQUIRE(vin);
        CHECK(left->global);
        CHECK(left->rotation == 180);
        CHECK(right->rotation == 0);
        CHECK_FALSE(plain->global);
        CHECK_FALSE(plain->hierarchical);
        CHECK(vin->hierarchical);
        CHECK(vin->shape == LabelShape::Input);
        CHECK(vin->rotation == 180);
    }
    // A picture (600 x 200 px at the 300 dpi of KiCad, twice as big, placed by its middle) and a table.
    REQUIRE(top.children[0].images.size() == 1);
    {
        const SchImage& picture = top.children[0].images[0];
        CHECK(std::abs(toMm(picture.width) - 101.6) < 0.01);
        CHECK(std::abs(toMm(picture.height) - 33.867) < 0.01);
        CHECK(std::abs(toMm(picture.at.x + picture.width / 2) - 50) < 0.01);
    }
    REQUIRE(top.children[0].tables.size() == 1);
    {
        const SchTable& table = top.children[0].tables[0];
        CHECK(table.columns == std::vector<Coord>{fromMm(30), fromMm(20)});
        CHECK(table.cells == std::vector<std::vector<std::string>>{{"Rev", "Date"}, {"A", "2026"}});
        CHECK(table.at == Point{fromMm(150), -fromMm(150)});
        CHECK(table.textSize == fromMm(2));
        CHECK(table.header);
    }
    // Drawings that are no part of the circuit come too: two lines, a frame, a circle, the frame of the text box.
    const std::vector<SymbolGraphic>& drawings = top.children[0].drawings;
    REQUIRE(drawings.size() == 6);
    CHECK(drawings[0].a == Point{fromMm(60), -fromMm(60)});
    // A polyline that comes back to its start is one polygon of three corners.
    CHECK(drawings[2].kind == SymbolGraphic::Kind::Polygon);
    CHECK(drawings[2].points.size() == 3);
    CHECK(drawings[2].points[2] == Point{fromMm(15), -fromMm(18)});
    CHECK(drawings[3].kind == SymbolGraphic::Kind::Rect);
    CHECK(drawings[4].kind == SymbolGraphic::Kind::Circle);
    CHECK(drawings[4].radius == fromMm(5));
    REQUIRE(top.children[0].texts.size() == 1);
    CHECK(top.children[0].texts[0].text == "Supply");
    // A bus alias is kept by its name: the label stays as written and stands for the signals of the set.
    CHECK(std::any_of(top.children[0].labels.begin(), top.children[0].labels.end(), [](const SchLabel& label) { return label.net == "PWR{CTRL SYNC}"; }));
    CHECK(top.children[0].busAliases == std::map<std::string, std::string>{{"CTRL", "EN PG"}});
    CHECK(busAliases(top) == std::map<std::string, std::string>{{"CTRL", "EN PG"}});
    CHECK(busMembers(writeOutBusAliases("PWR{CTRL SYNC}", busAliases(top))) == std::vector<std::string>{"PWR.EN", "PWR.PG", "PWR.SYNC"});
    CHECK(top.texts.size() == 1);
    CHECK(top.noConnects.size() == 1);
    CHECK(top.wires.size() == 8);  // both wires under the junction are cut in two

    const SchConnectivity nets = findSchematicNets(top);
    const auto netOf = [&](const std::string& reference, const std::string& pin) {
        for (const SchNet& net : nets.nets) {
            for (const auto& [r, p] : net.pins) {
                if (r == reference && p == pin) return net.name;
            }
        }
        return std::string("?");
    };
    CHECK(netOf("R1", "1") == "IN");
    CHECK(netOf("R1", "2") == "MID");       // through the junction on the crossing, to the global label
    CHECK(netOf("R2", "1") == "GND");       // mirrored top to bottom, the part has its pin 1 below
    CHECK(netOf("R2", "2") == "MID");
    CHECK(netOf("U7", "1") == "IN");        // into the sheet through its pin and the hierarchical label
    CHECK(netOf("U7", "3") == "MID");       // a global label is known on every sheet
    CHECK(netOf("U7", "2") == "GND");       // the hidden supply pin, by its name
    // The two PWR_FLAGs mark their nets; they do not make IN and GND one net.
    CHECK(netOf("R1", "1") != netOf("R2", "2"));
    for (const SchProblem& problem : nets.problems) {
        CHECK(problem.type != "no_footprint");
        CHECK(problem.type != "dangling_wire");
        CHECK(problem.type != "unconnected_pin");
    }
    // Only real parts go to the board.
    const io::Netlist netlist = io::schematicNetlist(top);
    CHECK(netlist.components.size() == 3);

    // The board.
    CHECK(board.thickness == fromMm(1.2));
    CHECK(board.copperLayers == 4);
    REQUIRE(board.outline.size() == 4);
    Coord minX = board.outline[0].x, minY = board.outline[0].y, maxX = minX, maxY = minY;
    for (Point p : board.outline) {
        minX = std::min(minX, p.x), maxX = std::max(maxX, p.x), minY = std::min(minY, p.y), maxY = std::max(maxY, p.y);
    }
    CHECK(minX == 0);
    CHECK(minY == 0);
    CHECK(maxX == fromMm(30));
    CHECK(maxY == fromMm(20));
    REQUIRE(board.footprints.size() == 2);
    const Footprint& front = board.footprints[0];
    const Footprint& back = board.footprints[1];
    CHECK(front.reference == "R1");
    CHECK(front.name == "R_0603");
    CHECK(front.position == Point{fromMm(10), fromMm(10)});
    CHECK(front.rotation == 90.0);
    CHECK(front.pads[0].shape == PadShape::RoundRect);
    CHECK(board.nets[front.pads[0].net].name == "IN");
    // Turned by 90 degrees, pad 1 lies below the middle of the part, as KiCad shows it.
    CHECK(padPosition(front, front.pads[0]) == Point{fromMm(10), fromMm(9.2)});
    CHECK(back.side == Side::Back);
    CHECK(back.reference == "R2");
    CHECK(board.nets[back.pads[0].net].name == "GND");
    // On the back the pad stays where the file has it on the board: 0.8 mm to the right of the middle
    // of the part and 0.5 mm below it (the file counts Y downwards).
    CHECK(padPosition(back, back.pads[0]) == Point{fromMm(20.8), fromMm(9.5)});
    CHECK(padPosition(back, back.pads[1]) == Point{fromMm(19.2), fromMm(9.5)});
    CHECK(back.graphics.size() >= 1);
    // Every layer comes over. What is drawn on the board itself: a text on the silkscreen, a
    // line and a frame on user layers. The hole in the outline is an opening cut through the board.
    std::map<std::string, int> drawn;
    for (const FootprintGraphic& graphic : board.drawings) ++drawn[drawLayerName(graphic.layer, graphic.back)];
    CHECK(drawn["F.SilkS"] == 4);
    CHECK(drawn["Dwgs.User"] == 2);  // KiCad's numbered user layers are drawings too
    CHECK(drawn["Edge.Cuts"] == 0);
    REQUIRE(board.cutouts.size() == 1);
    CHECK(board.cutouts[0].size() >= 4);
    const auto logo = std::find_if(board.drawings.begin(), board.drawings.end(), [](const FootprintGraphic& g) { return g.kind == FootprintGraphic::Kind::Text; });
    REQUIRE(logo != board.drawings.end());
    CHECK(logo->text == "LOGO");
    // Where a text stands against its place, and a text written mirrored on its own side.
    const auto textOf = [&](const char* words) {
        const auto found = std::find_if(board.drawings.begin(), board.drawings.end(), [&](const FootprintGraphic& g) { return g.text == words; });
        REQUIRE(found != board.drawings.end());
        return *found;
    };
    CHECK(textOf("LOGO").align == 0);
    CHECK(textOf("LEFT").align == -1);
    CHECK(textOf("LEFT").valign == -1);  // (justify left bottom): it stands on its place
    CHECK(textOf("LOGO").valign == 0);
    CHECK_FALSE(textOf("LEFT").mirrored);
    CHECK(textOf("UNDER").align == 1);
    CHECK(textOf("UNDER").font.empty());
    // A font drawn as outlines comes over by name, bold when the font has a bold face; its size keeps its ratio.
    CHECK(textOf("PRINTED").font == "DejaVu Sans Bold");
    CHECK(std::abs(textOf("PRINTED").stretch - 1.2) < 1e-9);
    CHECK_FALSE(textOf("UNDER").mirrored);  // on the back every text is mirrored; that is the usual
    CHECK(textOf("THROUGH").mirrored);
    CHECK(logo->a == Point{fromMm(5), fromMm(17)});
    CHECK(logo->size == fromMm(1.5));
    // Letters written in copper are etched: they become tracks of no net.
    REQUIRE(board.tracks.size() > 2);
    for (std::size_t i = 0; i + 2 < board.tracks.size(); ++i) {
        CHECK(board.tracks[i].net == 0);
        CHECK(board.tracks[i].layer == 0);
    }
    board.tracks.erase(board.tracks.begin(), board.tracks.end() - 2);
    // They are kept in the file with the rest.
    CHECK(io::readBoard(io::writeBoard(board)).drawings.size() == board.drawings.size());
    CHECK(board.tracks[0].layer == 0);
    CHECK(board.tracks[1].layer == 3);
    CHECK(board.nets[board.tracks[0].net].name == "MID");
    CHECK(board.tracks[0].a == Point{fromMm(10), fromMm(10.8)});
    REQUIRE(board.vias.size() == 2);
    CHECK(board.vias[0].drill == fromMm(0.4));
    CHECK(viaIsThrough(board, board.vias[0]));
    // A blind via keeps the two layers it joins.
    CHECK_FALSE(viaIsThrough(board, board.vias[1]));
    CHECK(viaFirstLayer(board, board.vias[1]) == 0);
    CHECK(viaLastLayer(board, board.vias[1]) == 1);
    // The zone of the file, and the filled shape drawn in copper: a pour of its outline on the front.
    REQUIRE(board.zones.size() == 2);
    CHECK(board.zones[1].layer == 3);
    CHECK(board.zones[0].layer == 0);
    CHECK(board.zones[0].outline.size() == 4);
    CHECK(board.zones[0].net == 0);
    CHECK(!board.zones[0].fill.empty());  // it stands alone and stays
    CHECK(board.zones[0].keepIslands);
    CHECK(board.zones[0].solid);  // drawn as it is, without clearance cut from it
    {
        const std::string kept = (std::filesystem::temp_directory_path() / "ctrlboard-copper-shape.ctrlboard").string();
        io::saveBoard(board, kept);
        const Board again = io::loadBoard(kept);
        REQUIRE(again.zones.size() == 2);
        CHECK(again.zones[0].net == 0);
        CHECK(again.zones[0].keepIslands);
        CHECK(again.zones[0].solid);
        CHECK(!again.zones[0].fill.empty());
    }
    std::swap(board.zones[0], board.zones[1]);
    CHECK(board.nets[board.zones[0].net].name == "GND");
    CHECK(board.zones[0].padConnection == Zone::PadConnection::Thermal);
    CHECK(board.zones[0].thermalGap == fromMm(0.4));
    CHECK(board.zones[0].hatched);
    CHECK(board.zones[0].hatchWidth == fromMm(0.6));
    CHECK(board.zones[0].hatchGap == fromMm(0.9));
    CHECK(board.zones[0].hatchAngle == 45);
    CHECK(!board.zones[0].fill.empty());
    // What each keepout forbids comes along; one that forbids nothing is left out.
    REQUIRE(board.keepouts.size() == 3);
    CHECK(board.keepouts[0].layer == -1);
    CHECK(board.keepouts[0].keepsTracks());
    CHECK(board.keepouts[0].keepsVias());
    CHECK(!board.keepouts[0].parts);
    CHECK(board.keepouts[1].layer == 0);
    CHECK(!board.keepouts[1].keepsTracks());
    CHECK(board.keepouts[1].keepsVias());
    CHECK(board.keepouts[2].copper);   // poured copper
    CHECK(!board.keepouts[2].keepsTracks());
    CHECK(!board.keepouts[2].keepsVias());
    CHECK(board.keepouts[2].parts);
    // The schematic and the board agree: every pin lies on the net the board has its pad on.
    for (const Footprint& part : board.footprints) {
        for (const Pad& pad : part.pads) {
            CHECK(netOf(part.reference, pad.name) == board.nets[pad.net].name);
        }
    }
    fs::remove_all(folder);
}

TEST_CASE("An EAGLE board and schematic come over") {
    const std::string brd = R"(<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE eagle SYSTEM "eagle.dtd">
<eagle version="9.6.2"><drawing><layers><layer number="1" name="Top"/></layers><board>
<plain>
<wire x1="0" y1="0" x2="30" y2="0" width="0" layer="20"/>
<wire x1="30" y1="0" x2="30" y2="20" width="0" layer="20"/>
<wire x1="30" y1="20" x2="0" y2="20" width="0" layer="20" curve="0"/>
<wire x1="0" y1="20" x2="0" y2="0" width="0" layer="20"/>
<circle x="25" y="15" radius="1.5" width="0" layer="20"/>
<text x="15" y="2" size="1.27" layer="21" align="center">A &amp; B</text>
</plain>
<libraries><library name="lib"><packages>
<package name="R0603">
<smd name="1" x="-0.8" y="0" dx="0.9" dy="1" layer="1" roundness="50"/>
<smd name="2" x="0.8" y="0" dx="0.9" dy="1" layer="1"/>
<wire x1="-1.5" y1="0.8" x2="1.5" y2="0.8" width="0.127" layer="21"/>
<text x="0" y="1.2" size="0.8" layer="25" align="bottom-center">&gt;NAME</text>
</package>
<package name="HDR2">
<pad name="1" x="-1.27" y="0" drill="1" shape="square"/>
<pad name="2" x="1.27" y="0" drill="1" diameter="1.8" shape="octagon"/>
<hole x="0" y="3" drill="2"/>
</package>
</packages></library></libraries>
<designrules name="default"><param name="rvPadTop" value="0.25"/><param name="rlMinPadTop" value="10mil"/><param name="rlMaxPadTop" value="20mil"/></designrules>
<elements>
<element name="R1" library="lib" package="R0603" value="10k" x="10" y="10" rot="R90"/>
<element name="R2" library="lib" package="R0603" value="1k" x="20" y="10" rot="MR90"/>
<element name="J1" library="lib" package="HDR2" value="" x="10" y="5" smashed="yes"><attribute name="NAME" x="8" y="6" size="1" layer="25" display="off"/></element>
</elements>
<signals>
<signal name="IN"><contactref element="R1" pad="1"/><contactref element="J1" pad="1"/>
<wire x1="10" y1="9.2" x2="10" y2="5" width="0.3" layer="1"/>
<wire x1="10" y1="5" x2="8.73" y2="5" width="0.3" layer="1" curve="90"/>
<via x="12" y="12" extent="1-16" drill="0.4"/>
<via x="13" y="12" extent="1-2" drill="0.3" diameter="0.6"/>
<wire x1="12" y1="12" x2="13" y2="12" width="0.2" layer="2"/>
</signal>
<signal name="GND"><contactref element="R2" pad="2"/>
<polygon width="0.254" layer="16" thermals="yes"><vertex x="1" y="1"/><vertex x="29" y="1"/><vertex x="29" y="19"/><vertex x="1" y="19"/></polygon>
</signal>
</signals></board></drawing></eagle>)";
    Board board;
    io::KicadProjectReport report;
    io::importEagleBoard(brd, board, &report);
    CHECK(board.outline.size() == 4);
    REQUIRE(board.cutouts.size() == 1);   // the round hole drawn on Dimension
    CHECK(board.copperLayers == 3);       // top, the inner layer 2 the signal uses, bottom
    REQUIRE(board.footprints.size() == 3);
    const Footprint& r1 = board.footprints[static_cast<std::size_t>(board.findFootprint("R1"))];
    CHECK(r1.position == Point{fromMm(10), fromMm(10)});
    CHECK(r1.rotation == 90);
    CHECK(r1.pads[0].shape == PadShape::RoundRect);
    CHECK(r1.pads[0].cornerRatio == 0.25);
    CHECK(r1.pads[1].shape == PadShape::Rect);
    CHECK(board.nets[static_cast<std::size_t>(r1.pads[0].net)].name == "IN");
    // R1.1 at -0.8 turned by 90 degrees lies 0.8 mm under its middle.
    CHECK(padPosition(r1, r1.pads[0]) == Point{fromMm(10), fromMm(9.2)});
    const Footprint& r2 = board.footprints[static_cast<std::size_t>(board.findFootprint("R2"))];
    CHECK(r2.side == Side::Back);
    CHECK(r2.rotation == 270);   // turned, then mirrored
    const Footprint& j1 = board.footprints[static_cast<std::size_t>(board.findFootprint("J1"))];
    CHECK(j1.pads[0].type == PadType::ThroughHole);
    CHECK(j1.pads[0].shape == PadShape::Rect);
    CHECK(j1.pads[0].width == fromMm(1 + 2 * 0.254));   // drill 1 and a quarter of it each side, but at least 10 mil
    CHECK(j1.pads[1].shape == PadShape::Polygon);
    CHECK(j1.pads[1].outline.size() == 8);
    CHECK(j1.pads[2].type == PadType::Mechanical);
    // The name of J1 is switched off: it is not written.
    CHECK(std::none_of(j1.graphics.begin(), j1.graphics.end(), [](const FootprintGraphic& g) { return g.text == "${REFERENCE}"; }));
    CHECK(std::any_of(r1.graphics.begin(), r1.graphics.end(), [](const FootprintGraphic& g) { return g.text == "${REFERENCE}" && g.align == 0 && g.valign == -1; }));
    // Tracks, the arc in pieces, vias through and blind, poured copper on the bottom.
    CHECK(board.tracks.size() > 3);
    REQUIRE(board.vias.size() == 2);
    CHECK(board.vias[0].from == 0);
    CHECK(board.vias[0].to == -1);
    CHECK(board.vias[1].to == 1);
    CHECK(board.vias[0].diameter == fromMm(0.4 + 2 * 0.254));
    REQUIRE(board.zones.size() == 1);
    CHECK(board.zones[0].layer == 2);
    CHECK(board.nets[static_cast<std::size_t>(board.zones[0].net)].name == "GND");
    REQUIRE(board.drawings.size() == 1);
    CHECK(board.drawings[0].text == "A & B");

    const std::string sch = R"(<?xml version="1.0" encoding="utf-8"?>
<eagle version="9.6.2"><drawing><schematic>
<libraries>
<library name="lib"><symbols>
<symbol name="R"><wire x1="-2.54" y1="-1" x2="2.54" y2="-1" width="0.254" layer="94"/><pin name="1" x="-5.08" y="0" visible="off" length="short" direction="pas"/><pin name="2" x="5.08" y="0" visible="off" length="short" direction="pas" rot="R180"/></symbol>
<symbol name="NAND"><pin name="A" x="-7.62" y="2.54" length="middle" direction="in"/><pin name="Y" x="7.62" y="0" length="middle" direction="out" rot="R180"/></symbol>
<symbol name="GND"><pin name="GND" x="0" y="0" visible="off" length="short" direction="sup" rot="R90"/></symbol>
</symbols><devicesets>
<deviceset name="R" prefix="R"><gates><gate name="G$1" symbol="R" x="0" y="0"/></gates><devices><device name="0603" package="R0603"><connects><connect gate="G$1" pin="1" pad="1"/><connect gate="G$1" pin="2" pad="2"/></connects></device></devices></deviceset>
<deviceset name="7400" prefix="IC"><gates><gate name="A" symbol="NAND" x="0" y="0"/><gate name="B" symbol="NAND" x="0" y="10"/></gates><devices><device name="N" package="DIL14"><connects><connect gate="A" pin="A" pad="1"/><connect gate="A" pin="Y" pad="3"/><connect gate="B" pin="A" pad="4 5"/><connect gate="B" pin="Y" pad="6"/></connects></device></devices></deviceset>
<deviceset name="GND"><gates><gate name="1" symbol="GND" x="0" y="0"/></gates><devices><device name=""/></devices></deviceset>
</devicesets></library>
</libraries>
<parts>
<part name="R1" library="lib" deviceset="R" device="0603" value="10k"><attribute name="MPN" value="RC0603"/></part>
<part name="IC1" library="lib" deviceset="7400" device="N"/>
<part name="GND1" library="lib" deviceset="GND" device=""/>
</parts>
<sheets>
<sheet><instances>
<instance part="R1" gate="G$1" x="10.16" y="10.16" rot="MR90"/>
<instance part="IC1" gate="A" x="50.8" y="10.16"/>
<instance part="IC1" gate="B" x="50.8" y="30.48"/>
<instance part="GND1" gate="1" x="10.16" y="0"/>
</instances>
<nets>
<net name="GND"><segment><pinref part="R1" gate="G$1" pin="1"/><pinref part="GND1" gate="1" pin="GND"/><wire x1="10.16" y1="5.08" x2="10.16" y2="0" width="0.1524" layer="91"/></segment></net>
<net name="SIG"><segment><pinref part="R1" gate="G$1" pin="2"/><wire x1="10.16" y1="15.24" x2="10.16" y2="20.32" width="0.1524" layer="91"/><label x="10.16" y="20.32" size="1.778" layer="95"/></segment></net>
</nets>
<plain><text x="0" y="40" size="2.54" layer="97">Note</text></plain>
</sheet>
<sheet><nets><net name="SIG"><segment><wire x1="0" y1="0" x2="5.08" y2="0" width="0.1524" layer="91"/></segment></net></nets></sheet>
</sheets></schematic></drawing></eagle>)";
    const Schematic schematic = io::importEagleSchematic(sch, &report);
    REQUIRE(schematic.symbols.size() == 4);
    const int r = schematic.findSymbol("R1");
    REQUIRE(r >= 0);
    const SchSymbol& resistor = schematic.symbols[static_cast<std::size_t>(r)];
    CHECK(resistor.value == "10k");
    CHECK(resistor.footprint == "R0603");
    CHECK(resistor.fields.at("mpn") == "RC0603");
    CHECK(resistor.mirror);
    CHECK(resistor.rotation == 90);
    CHECK(resistor.symbol.hidePinNumbers);
    // The two gates of the 7400 are two units of one part; a pin on two pads takes the first.
    int units = 0;
    for (const SchSymbol& symbol : schematic.symbols) {
        if (symbol.reference == "IC1") {
            ++units;
            CHECK(symbol.symbol.units == 2);
            for (const SymbolPin& pin : symbol.symbol.pins) {
                if (symbol.unit == 2 && pin.name == "A") CHECK(pin.number == "4");
                if (pin.name == "Y") CHECK(pin.type == PinType::Output);
            }
        }
    }
    CHECK(units == 2);
    // The supply symbol joins GND by its value; its net name is not written again.
    const auto power = std::find_if(schematic.symbols.begin(), schematic.symbols.end(), [](const SchSymbol& s) { return s.symbol.power; });
    REQUIRE(power != schematic.symbols.end());
    CHECK(power->value == "GND");
    CHECK(std::none_of(schematic.labels.begin(), schematic.labels.end(), [](const SchLabel& l) { return l.net == "GND"; }));
    // SIG runs over both sheets: a box for the second, and the name is global on both.
    REQUIRE(schematic.children.size() == 1);
    CHECK(std::any_of(schematic.labels.begin(), schematic.labels.end(), [](const SchLabel& l) { return l.net == "SIG" && l.global; }));
    CHECK(std::any_of(schematic.children[0].labels.begin(), schematic.children[0].labels.end(), [](const SchLabel& l) { return l.net == "SIG" && l.global; }));
    REQUIRE(schematic.texts.size() == 1);
    CHECK(schematic.texts[0].text == "Note");
    // The pins of R1 meet the wires: mirrored and turned, its pin 2 is down on GND.
    bool grounded = false;
    for (const SchNet& net : findSchematicNets(schematic).nets) {
        if (net.name == "GND") grounded = std::find(net.pins.begin(), net.pins.end(), std::pair<std::string, std::string>{"R1", "2"}) != net.pins.end();
    }
    CHECK(grounded);
    CHECK_THROWS(io::importEagleSchematic("<notEagle/>"));
}

namespace {

// A small OLE compound file: every stream in whole 512-byte sectors (no mini stream: its cutoff is 0).
std::string compoundFile(const std::vector<std::pair<std::string, std::string>>& streams) {
    // Directory: root, then storages and streams ("Board6/Data" makes "Board6" with "Data" in it).
    struct Entry {
        std::string name;
        int type;
        std::uint32_t left = 0xFFFFFFFF, right = 0xFFFFFFFF, child = 0xFFFFFFFF, start = 0xFFFFFFFE, size = 0;
    };
    std::vector<Entry> entries = {{"Root Entry", 5}};
    std::vector<std::string> data;
    std::map<std::string, std::size_t> storages;
    const auto link = [&](std::size_t parent, std::size_t child) {
        // Each new child hangs on the right of the last one.
        if (entries[parent].child == 0xFFFFFFFF) {
            entries[parent].child = static_cast<std::uint32_t>(child);
            return;
        }
        std::size_t at = entries[parent].child;
        while (entries[at].right != 0xFFFFFFFF) at = entries[at].right;
        entries[at].right = static_cast<std::uint32_t>(child);
    };
    for (const auto& [path, bytes] : streams) {
        std::size_t parent = 0;
        std::string name = path;
        if (const std::size_t slash = path.find('/'); slash != std::string::npos) {
            const std::string storage = path.substr(0, slash);
            if (!storages.count(storage)) {
                storages[storage] = entries.size();
                entries.push_back({storage, 1});
                link(0, entries.size() - 1);
            }
            parent = storages[storage];
            name = path.substr(slash + 1);
        }
        entries.push_back({name, 2});
        entries.back().size = static_cast<std::uint32_t>(bytes.size());
        data.push_back(bytes);
        link(parent, entries.size() - 1);
    }
    // Sectors: 0 the FAT, then the directory, then the streams.
    const std::size_t dirSectors = (entries.size() * 128 + 511) / 512;
    std::vector<std::uint32_t> fat = {0xFFFFFFFD};
    for (std::size_t i = 0; i < dirSectors; ++i) fat.push_back(i + 1 < dirSectors ? static_cast<std::uint32_t>(fat.size() + 1) : 0xFFFFFFFE);
    std::string body;
    std::size_t streamIndex = 0;
    for (Entry& e : entries) {
        if (e.type != 2) continue;
        const std::string& bytes = data[streamIndex++];
        const std::size_t count = std::max<std::size_t>(1, (bytes.size() + 511) / 512);
        e.start = static_cast<std::uint32_t>(fat.size());
        for (std::size_t i = 0; i < count; ++i) fat.push_back(i + 1 < count ? static_cast<std::uint32_t>(fat.size() + 1) : 0xFFFFFFFE);
        std::string padded = bytes;
        padded.resize(count * 512, '\0');
        body += padded;
    }
    REQUIRE(fat.size() <= 128);
    const auto put32 = [](std::string& out, std::size_t at, std::uint32_t v) { std::memcpy(&out[at], &v, 4); };
    const auto put16 = [](std::string& out, std::size_t at, std::uint16_t v) { std::memcpy(&out[at], &v, 2); };
    std::string header(512, '\0');
    header.replace(0, 8, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8);
    put16(header, 0x1A, 3);
    put16(header, 0x1C, 0xFFFE);
    put16(header, 0x1E, 9);
    put16(header, 0x20, 6);
    put32(header, 0x2C, 1);
    put32(header, 0x30, 1);
    put32(header, 0x38, 0);   // every stream in sectors
    put32(header, 0x3C, 0xFFFFFFFE);
    put32(header, 0x44, 0xFFFFFFFE);
    for (int i = 0; i < 109; ++i) put32(header, 0x4C + 4 * i, i == 0 ? 0 : 0xFFFFFFFF);
    std::string fatSector(512, '\xFF');
    for (std::size_t i = 0; i < fat.size(); ++i) put32(fatSector, 4 * i, fat[i]);
    std::string dir(dirSectors * 512, '\0');
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::size_t at = i * 128;
        for (std::size_t k = 0; k < entries[i].name.size(); ++k) put16(dir, at + 2 * k, static_cast<unsigned char>(entries[i].name[k]));
        put16(dir, at + 0x40, static_cast<std::uint16_t>(2 * entries[i].name.size() + 2));
        dir[at + 0x42] = static_cast<char>(entries[i].type);
        put32(dir, at + 0x44, entries[i].left);
        put32(dir, at + 0x48, entries[i].right);
        put32(dir, at + 0x4C, entries[i].child);
        put32(dir, at + 0x74, entries[i].start);
        put32(dir, at + 0x78, entries[i].size);
    }
    return header + fatSector + dir + body;
}

// Text records as Altium writes them: the length, then "|KEY=VALUE..." and a closing zero.
std::string altiumRecords(const std::vector<std::string>& records) {
    std::string out;
    for (const std::string& r : records) {
        const std::uint32_t n = static_cast<std::uint32_t>(r.size() + 1);
        out.append(reinterpret_cast<const char*>(&n), 4);
        out += r;
        out += '\0';
    }
    return out;
}

template <typename T>
void putBytes(std::string& out, std::size_t at, T v) {
    if (out.size() < at + sizeof(T)) out.resize(at + sizeof(T), '\0');
    std::memcpy(&out[at], &v, sizeof(T));
}

// A binary record of one part: its type, then the part with its length.
std::string altiumBinary(int type, const std::vector<std::string>& parts) {
    std::string out(1, static_cast<char>(type));
    for (const std::string& p : parts) {
        const std::uint32_t n = static_cast<std::uint32_t>(p.size());
        out.append(reinterpret_cast<const char*>(&n), 4);
        out += p;
    }
    return out;
}

// In Altium's unit: a ten thousandth of a mil.
std::int32_t mils(double m) { return static_cast<std::int32_t>(std::llround(m * 10000)); }

}  // namespace

TEST_CASE("an Altium board's regions and texts come over") {
    const std::string boardData = altiumRecords({"|RECORD=Board|KIND0=0|VX0=1000mil|VY0=1000mil|KIND1=0|VX1=2000mil|VY1=1000mil"
                                                 "|KIND2=0|VX2=2000mil|VY2=1500mil|KIND3=0|VX3=1000mil|VY3=1500mil"});
    const std::string nets = altiumRecords({"|NAME=GND", "|NAME=VCC"});
    const std::string components = altiumRecords({"|X=1200mil|Y=1200mil|ROTATION=0.000|LAYER=TOP|SOURCEDESIGNATOR=R1|PATTERN=R0603|COMMENT=10k|NAMEON=TRUE",
                                                  "|X=1800mil|Y=1300mil|ROTATION=0.000|LAYER=TOP|SOURCEDESIGNATOR=R2|PATTERN=R0603|NAMEON=FALSE"});
    // A region as ShapeBasedRegions6 writes it: corners with arcs, the first again at the end, then holes.
    const auto region = [](int layer, int flags2, int net, int polygon, const std::string& props, const std::vector<std::pair<double, double>>& corners,
                           const std::vector<std::vector<std::pair<double, double>>>& holes) {
        std::string d;
        putBytes<std::uint8_t>(d, 0, static_cast<std::uint8_t>(layer));
        putBytes<std::uint8_t>(d, 2, static_cast<std::uint8_t>(flags2));
        putBytes<std::uint16_t>(d, 3, static_cast<std::uint16_t>(net));
        putBytes<std::uint16_t>(d, 5, static_cast<std::uint16_t>(polygon));
        putBytes<std::uint16_t>(d, 7, 0xFFFF);
        putBytes<std::uint16_t>(d, 14, static_cast<std::uint16_t>(holes.size()));
        putBytes<std::uint32_t>(d, 18, static_cast<std::uint32_t>(props.size() + 1));
        d += props + '\0';
        putBytes<std::uint32_t>(d, d.size(), static_cast<std::uint32_t>(corners.size()));
        for (std::size_t i = 0; i <= corners.size(); ++i) {
            const auto [x, y] = corners[i % corners.size()];
            const std::size_t at = d.size();
            putBytes<std::uint8_t>(d, at, 0);
            putBytes<std::int32_t>(d, at + 1, mils(x));
            putBytes<std::int32_t>(d, at + 5, mils(y));
            d.resize(at + 37, '\0');
        }
        for (const auto& hole : holes) {
            putBytes<std::uint32_t>(d, d.size(), static_cast<std::uint32_t>(hole.size()));
            for (const auto [x, y] : hole) {
                putBytes<double>(d, d.size(), x * 10000);
                putBytes<double>(d, d.size(), y * 10000);
            }
        }
        return altiumBinary(11, {d});
    };
    const auto square = [](double x, double y, double size) {
        return std::vector<std::pair<double, double>>{{x, y}, {x + size, y}, {x + size, y + size}, {x, y + size}};
    };
    const std::string regions = region(1, 0, 1, 0xFFFF, "|KIND=0", square(1100, 1100, 200), {square(1150, 1150, 100)}) +
                                region(1, 0, 0, 0, "|KIND=0", square(1100, 1100, 50), {}) +                    // the fill of a pour: skipped
                                region(74, 0, 0xFFFF, 0xFFFF, "|KIND=0|ISBOARDCUTOUT=TRUE", square(1500, 1100, 100), {}) +
                                region(1, 2, 0xFFFF, 0xFFFF, "|KIND=0", square(1700, 1100, 100), {}) +       // a keep-out on top
                                region(37, 0, 0xFFFF, 0xFFFF, "|KIND=0", square(1700, 1300, 50), {});        // solder mask: left out
    const auto text = [](int layer, int component, double x, double y, const std::string& words, bool designator) {
        std::string d;
        putBytes<std::uint8_t>(d, 0, static_cast<std::uint8_t>(layer));
        putBytes<std::uint16_t>(d, 7, static_cast<std::uint16_t>(component));
        putBytes<std::int32_t>(d, 13, mils(x));
        putBytes<std::int32_t>(d, 17, mils(y));
        putBytes<std::int32_t>(d, 21, mils(50));
        putBytes<double>(d, 27, 90.0);
        putBytes<std::int32_t>(d, 36, mils(8));
        putBytes<std::uint8_t>(d, 41, designator ? 1 : 0);
        d.resize(123, '\0');
        return altiumBinary(5, {d, std::string(1, static_cast<char>(words.size())) + words});
    };
    const std::string texts = text(33, 0xFFFF, 1100, 1400, "HELLO", false) + text(33, 0, 1250, 1200, "R1", true) +
                              text(33, 1, 1850, 1300, "R2", true) +       // its name is hidden
                              text(32, 0xFFFF, 1400, 1400, "X", false) +   // letters in copper on the bottom
                              text(33, 0xFFFF, 1100, 1450, "'.Layer_Name'", false) +
                              text(33, 0xFFFF, 1100, 1480, "Rev '.PCB_Revision'", false);   // a parameter of the project
    // Dimensions: two bytes and a block of properties each. A linear one measuring along x the 300 mil
    // between two points (the second also 100 mil higher), its line 200 mil below; and a radial one.
    const auto dimension = [](const std::string& props) {
        std::string d("\x01\x00", 2);
        putBytes<std::uint32_t>(d, 2, static_cast<std::uint32_t>(props.size() + 1));
        return d + props + '\0';
    };
    const std::string dimensions =
        dimension("|LAYER=MECHANICAL2|DIMENSIONKIND=1|X1=1200mil|Y1=1000mil|ANGLE= 0.0E+0000|TEXTHEIGHT=40mil|REFERENCES_COUNT=2"
                  "|REFERENCE0POINTX=1100mil|REFERENCE0POINTY=1200mil|REFERENCE1POINTX=1400mil|REFERENCE1POINTY=1300mil") +
        dimension("|LAYER=MECHANICAL2|DIMENSIONKIND=3|X1=1200mil|Y1=1000mil|TEXTX=1500mil|TEXTY=1300mil|TEXTHEIGHT=40mil|LINEWIDTH=8mil|REFERENCES_COUNT=2"
                  "|REFERENCE0POINTX=1100mil|REFERENCE0POINTY=1200mil|REFERENCE1POINTX=1300mil|REFERENCE1POINTY=1200mil") +
        dimension("|LAYER=MECHANICAL2|DIMENSIONKIND=2|X1=1200mil|Y1=1000mil|REFERENCES_COUNT=2|REFERENCE0POINTX=1100mil|REFERENCE0POINTY=1200mil");
    const std::string file = compoundFile({{"Board6/Data", boardData},
                                           {"Nets6/Data", nets},
                                           {"Components6/Data", components},
                                           {"ShapeBasedRegions6/Data", regions},
                                           {"Texts6/Data", texts},
                                           {"Dimensions6/Data", dimensions}});
    Board board;
    io::KicadProjectReport report;
    io::importAltiumBoard(file, board, &report);
    // The copper region of VCC with its hole joined to the outline by a cut.
    REQUIRE(board.zones.size() == 1);
    CHECK(board.nets[static_cast<std::size_t>(board.zones[0].net)].name == "VCC");
    CHECK(board.zones[0].layer == 0);
    CHECK(board.zones[0].outline.size() == 10);
    CHECK(std::count(board.zones[0].outline.begin(), board.zones[0].outline.end(), Point{fromMm(3.81), fromMm(3.81)}) == 2);   // the hole's corner, where the cut meets it
    REQUIRE(board.cutouts.size() == 1);
    CHECK(board.cutouts[0][0] == Point{fromMm(12.7), fromMm(2.54)});
    REQUIRE(board.keepouts.size() == 1);
    CHECK(board.keepouts[0].layer == 0);
    // Texts: one on the board, the shown name of R1 at its place, none for R2; the copper letters as tracks.
    REQUIRE(std::count_if(board.drawings.begin(), board.drawings.end(), [](const FootprintGraphic& g) { return g.group == 0; }) == 5);   // and the radial dimension's leader and text
    CHECK(board.drawings[0].kind == FootprintGraphic::Kind::Text);
    CHECK(board.drawings[0].text == "HELLO");
    CHECK(board.drawings[1].text == "Top Overlay");   // the special string of the layer's name
    CHECK(board.drawings[0].size == fromMm(1.27));
    CHECK(board.drawings[0].rotation == 90);
    CHECK(board.drawings[0].align == -1);
    const auto names = [](const Footprint& part) {
        return std::count_if(part.graphics.begin(), part.graphics.end(), [](const FootprintGraphic& g) {
            return g.kind == FootprintGraphic::Kind::Text && g.layer == DrawLayer::Silkscreen && g.text == "${REFERENCE}";
        });
    };
    REQUIRE(board.footprints.size() == 2);
    CHECK(names(board.footprints[0]) == 1);
    CHECK(names(board.footprints[1]) == 0);
    const auto r1name = std::find_if(board.footprints[0].graphics.begin(), board.footprints[0].graphics.end(),
                                     [](const FootprintGraphic& g) { return g.layer == DrawLayer::Silkscreen; });
    CHECK(r1name->a == Point{fromMm(1.27), 0});
    CHECK(!board.tracks.empty());
    CHECK(std::all_of(board.tracks.begin(), board.tracks.end(), [&](const Track& t) { return t.layer == board.copperLayers - 1 && t.net == 0; }));
    CHECK(std::find(report.notes.begin(), report.notes.end(), "Regions on mask, paste and mechanical layers and cutouts of poured copper were left out.") != report.notes.end());
    // The linear dimension: 7.62 mm along x, from (100, 200) mil, its line 5.08 mm below; the radial one is noted.
    // (its ends lie on nothing, so it is drawings of one group that do not follow anything)
    const auto value = std::find_if(board.drawings.begin(), board.drawings.end(), [](const FootprintGraphic& g) { return g.kind == FootprintGraphic::Kind::Text && g.text == "7.62"; });
    REQUIRE(value != board.drawings.end());
    CHECK(value->group != 0);
    CHECK(value->layer == DrawLayer::Drawings);
    CHECK(value->size == fromMm(1.016));
    // The dimension line lies 5.08 mm below the points, at y = 0, from x = 2.54 to 10.16 mm.
    CHECK(std::any_of(board.drawings.begin(), board.drawings.end(), [](const FootprintGraphic& g) {
        return g.kind == FootprintGraphic::Kind::Line && g.a.y == 0 && g.b.y == 0 && std::min(g.a.x, g.b.x) == fromMm(2.54) && std::max(g.a.x, g.b.x) == fromMm(10.16);
    }));
    // The radial one: a leader from the point on the arc to the text, and the radius, 200 mil.
    const auto radius = std::find_if(board.drawings.begin(), board.drawings.end(), [](const FootprintGraphic& g) { return g.kind == FootprintGraphic::Kind::Text && g.text == "R5.08 mm"; });
    REQUIRE(radius != board.drawings.end());
    CHECK(radius->a == Point{fromMm(12.7), fromMm(7.62)});
    CHECK(radius->size == fromMm(1.016));
    CHECK(std::any_of(board.drawings.begin(), board.drawings.end(), [](const FootprintGraphic& g) {
        return g.kind == FootprintGraphic::Kind::Line && g.a == Point{fromMm(7.62), fromMm(5.08)} && g.b == Point{fromMm(12.7), fromMm(7.62)} && g.width == fromMm(0.2032);
    }));
    // The angular one is left out, and said so.
    CHECK(std::find(report.notes.begin(), report.notes.end(), "Dimensions other than linear and radial ones (angles, leaders, datums, diameters) were left out.") != report.notes.end());
    // A parameter of the project: as written and said so without the project, filled in with it.
    CHECK(board.drawings[2].text == "Rev '.PCB_Revision'");
    CHECK(std::find(report.notes.begin(), report.notes.end(), "Special strings of Altium other than the name, comment and layer (.PCB_Revision and the like) stay as written.") != report.notes.end());
    Board withProject;
    io::KicadProjectReport projectReport;
    io::importAltiumBoard(file, withProject, &projectReport, {{"PCB_Revision", "B"}, {"Designer", "P. K."}});
    CHECK(withProject.drawings[2].text == "Rev B");
    CHECK(std::find(projectReport.notes.begin(), projectReport.notes.end(), "Special strings of Altium other than the name, comment and layer (.PCB_Revision and the like) stay as written.") == projectReport.notes.end());
    // The same through the project file, which names the board and holds the parameters.
    {
        namespace fs = std::filesystem;
        const fs::path folder = fs::temp_directory_path() / "ctrlboard-altium-project";
        fs::create_directories(folder);
        std::ofstream(folder / "demo.PcbDoc", std::ios::binary) << file;
        std::ofstream(folder / "demo.PrjPcb", std::ios::binary) << "[Design]\r\nVersion=1.0\r\n\r\n[Document1]\r\nDocumentPath=demo.PcbDoc\r\n\r\n"
                                                                    "[Parameter1]\r\nName=PCB_Revision\r\nValue=C\r\n";
        const Board project = io::importAltiumProject((folder / "demo.PrjPcb").string());
        CHECK(project.drawings[2].text == "Rev C");
        fs::remove_all(folder);
    }
}

TEST_CASE("an Altium board comes over: outline, components with pads, tracks, vias and nets") {
    const std::string boardData = altiumRecords({"|RECORD=Board|KIND0=0|VX0=1000mil|VY0=1000mil|KIND1=0|VX1=2000mil|VY1=1000mil"
                                                 "|KIND2=0|VX2=2000mil|VY2=1500mil|KIND3=0|VX3=1000mil|VY3=1500mil"});
    const std::string nets = altiumRecords({"|NAME=GND", "|NAME=VCC"});
    const std::string components = altiumRecords({"|X=1200mil|Y=1200mil|ROTATION=90.000|LAYER=TOP|SOURCEDESIGNATOR=R1|PATTERN=R0603|COMMENT=10k",
                                                  "|X=1800mil|Y=1300mil|ROTATION=0.000|LAYER=BOTTOM|SOURCEDESIGNATOR=C1|PATTERN=C0603|COMMENT=100n"});
    // Pads: R1 pad 1 at (1200, 1230) on top, its net GND; C1 pad 1 at (1830, 1300) through hole, net VCC.
    const auto pad = [](const std::string& name, int layer, int net, int component, double x, double y, double size, double hole, int shape) {
        std::string d;
        putBytes<std::uint8_t>(d, 0, static_cast<std::uint8_t>(layer));
        putBytes<std::uint16_t>(d, 3, static_cast<std::uint16_t>(net));
        putBytes<std::uint16_t>(d, 7, static_cast<std::uint16_t>(component));
        putBytes<std::int32_t>(d, 13, mils(x));
        putBytes<std::int32_t>(d, 17, mils(y));
        putBytes<std::int32_t>(d, 21, mils(size));
        putBytes<std::int32_t>(d, 25, mils(size));
        putBytes<std::int32_t>(d, 45, mils(hole));
        putBytes<std::uint8_t>(d, 49, static_cast<std::uint8_t>(shape));
        putBytes<double>(d, 52, 0.0);
        putBytes<std::uint8_t>(d, 60, 1);
        d.resize(120, '\0');
        return altiumBinary(2, {std::string(1, static_cast<char>(name.size())) + name, "", "", "", d, ""});
    };
    const std::string pads = pad("1", 1, 0, 0, 1200, 1230, 30, 0, 2) + pad("1", 74, 1, 1, 1830, 1300, 60, 35, 1) +
                             pad("1", 33, 0xFFFF, 0xFFFF, 1500, 1400, 20, 0, 1);   // a logo of pads: left out
    const auto track = [](int layer, int net, double x1, double y1, double x2, double y2, double width) {
        std::string d;
        putBytes<std::uint8_t>(d, 0, static_cast<std::uint8_t>(layer));
        putBytes<std::uint16_t>(d, 3, static_cast<std::uint16_t>(net));
        putBytes<std::uint16_t>(d, 7, 0xFFFF);
        putBytes<std::int32_t>(d, 13, mils(x1));
        putBytes<std::int32_t>(d, 17, mils(y1));
        putBytes<std::int32_t>(d, 21, mils(x2));
        putBytes<std::int32_t>(d, 25, mils(y2));
        putBytes<std::int32_t>(d, 29, mils(width));
        d.resize(49, '\0');
        return altiumBinary(4, {d});
    };
    std::string via;
    putBytes<std::uint8_t>(via, 0, 74);
    putBytes<std::uint16_t>(via, 3, 1);
    putBytes<std::int32_t>(via, 13, mils(1500));
    putBytes<std::int32_t>(via, 17, mils(1300));
    putBytes<std::int32_t>(via, 21, mils(24));
    putBytes<std::int32_t>(via, 25, mils(12));
    putBytes<std::uint8_t>(via, 29, 1);
    putBytes<std::uint8_t>(via, 30, 32);
    via.resize(60, '\0');
    // Fills: copper of VCC on the bottom, a keep-out, a filled square of the overlay turned by 45°.
    const auto fill = [](int layer, int net, double x1, double y1, double x2, double y2, double turn) {
        std::string d;
        putBytes<std::uint8_t>(d, 0, static_cast<std::uint8_t>(layer));
        putBytes<std::uint16_t>(d, 3, static_cast<std::uint16_t>(net));
        putBytes<std::uint16_t>(d, 7, 0xFFFF);
        putBytes<std::int32_t>(d, 13, mils(x1));
        putBytes<std::int32_t>(d, 17, mils(y1));
        putBytes<std::int32_t>(d, 21, mils(x2));
        putBytes<std::int32_t>(d, 25, mils(y2));
        putBytes<double>(d, 29, turn);
        d.resize(46, '\0');
        return altiumBinary(6, {d});
    };
    const std::string fills = fill(32, 1, 1100, 1100, 1300, 1200, 0) + fill(56, 0xFFFF, 1900, 1400, 1950, 1450, 0) + fill(33, 0xFFFF, 1600, 1100, 1700, 1200, 45);
    const std::string file = compoundFile({{"Board6/Data", boardData},
                                           {"Nets6/Data", nets},
                                           {"Components6/Data", components},
                                           {"Pads6/Data", pads},
                                           {"Tracks6/Data", track(32, 1, 1500, 1300, 1830, 1300, 10) + track(33, 0xFFFF, 1000, 1000, 1100, 1000, 5)},
                                           {"Vias6/Data", altiumBinary(3, {via})},
                                           {"Fills6/Data", fills}});
    REQUIRE(io::readCompoundFile(file).size() == 7);
    Board board;
    io::KicadProjectReport report;
    io::importAltiumBoard(file, board, &report);
    // The outline's lower left corner is the origin: 1000 mil = 25.4 mm wide, 500 mil = 12.7 mm high.
    REQUIRE(board.outline.size() == 4);
    CHECK(board.outline[1] == Point{fromMm(25.4), 0});
    CHECK(board.outline[2] == Point{fromMm(25.4), fromMm(12.7)});
    REQUIRE(board.footprints.size() == 2);
    const Footprint& r1 = board.footprints[0];
    CHECK(r1.reference == "R1");
    CHECK(r1.value == "10k");
    CHECK(r1.name == "R0603");
    CHECK(r1.rotation == 90);
    CHECK(r1.position == Point{fromMm(5.08), fromMm(5.08)});
    REQUIRE(r1.pads.size() == 1);
    CHECK(r1.pads[0].type == PadType::Smd);
    CHECK(r1.pads[0].shape == PadShape::Rect);
    CHECK(board.nets[static_cast<std::size_t>(r1.pads[0].net)].name == "GND");
    // Turned by 90 degrees, the pad 30 mil above the middle lies 30 mil along the footprint's own x.
    CHECK(r1.pads[0].offset == Point{fromMm(0.762), 0});
    const Footprint& c1 = board.footprints[1];
    CHECK(c1.side == Side::Back);
    REQUIRE(c1.pads.size() == 1);
    CHECK(c1.pads[0].type == PadType::ThroughHole);
    CHECK(c1.pads[0].shape == PadShape::Circle);
    CHECK(c1.pads[0].drill == fromMm(0.889));
    // On the back the footprint's own x runs the other way.
    CHECK(c1.pads[0].offset == Point{-fromMm(0.762), 0});
    CHECK(board.nets[static_cast<std::size_t>(c1.pads[0].net)].name == "VCC");
    REQUIRE(board.tracks.size() == 1);
    CHECK(board.tracks[0].layer == board.copperLayers - 1);
    CHECK(board.nets[static_cast<std::size_t>(board.tracks[0].net)].name == "VCC");
    CHECK(board.tracks[0].width == fromMm(0.254));
    REQUIRE(board.drawings.size() == 2);   // the overlay line and the filled square
    CHECK(board.drawings[1].kind == FootprintGraphic::Kind::Polygon);
    CHECK(board.drawings[1].filled);
    // Turned by 45°: a corner of the 100 mil square at its middle plus 70.7 mil along y.
    CHECK(std::any_of(board.drawings[1].points.begin(), board.drawings[1].points.end(), [](Point p) {
        return std::abs(p.x - fromMm((1650 - 1000) * 0.0254)) < 2000 && std::abs(p.y - fromMm((1150 + 70.7107 - 1000) * 0.0254)) < 2000;
    }));
    // The copper fill: copper of VCC on the bottom where the fill is; the keep-out fill: no copper there.
    REQUIRE(board.zones.size() == 1);
    CHECK(board.nets[static_cast<std::size_t>(board.zones[0].net)].name == "VCC");
    CHECK(board.zones[0].layer == board.copperLayers - 1);
    CHECK(board.zones[0].outline[0] == Point{fromMm(2.54), fromMm(2.54)});
    REQUIRE(board.keepouts.size() == 1);
    CHECK(board.keepouts[0].layer == -1);
    CHECK(board.keepouts[0].outline[0] == Point{fromMm(22.86), fromMm(10.16)});
    REQUIRE(board.vias.size() == 1);
    CHECK(board.vias[0].drill == fromMm(0.3048));
    CHECK(board.vias[0].from == 0);   // through the whole board
    CHECK(board.vias[0].to == -1);
    CHECK(!report.notes.empty());
    Board none;
    CHECK_THROWS(io::importAltiumBoard("not a compound file", none));
}

TEST_CASE("An Altium board keeps its layer stack with internal planes, its rules and its order of pouring", "[io][layers]") {
    // As miniFOC and eDP: top, plane GND, a middle layer, bottom. A line on the plane splits it and is no copper.
    const std::string boardData = altiumRecords({"|RECORD=Board|KIND0=0|VX0=1000mil|VY0=1000mil|KIND1=0|VX1=2000mil|VY1=1000mil"
                                                 "|KIND2=0|VX2=2000mil|VY2=1500mil|KIND3=0|VX3=1000mil|VY3=1500mil"
                                                 "|LAYER1NEXT=39|LAYER39NEXT=2|LAYER2NEXT=32|LAYER32NEXT=0|PLANE1NETNAME=GND|PLANE2NETNAME=(No Net)"});
    const std::string nets = altiumRecords({"|NAME=GND", "|NAME=VCC"});
    const auto track = [](int layer, int net, double x1, double y1, double x2, double y2, double width) {
        std::string d;
        putBytes<std::uint8_t>(d, 0, static_cast<std::uint8_t>(layer));
        putBytes<std::uint16_t>(d, 3, static_cast<std::uint16_t>(net));
        putBytes<std::uint16_t>(d, 7, 0xFFFF);
        putBytes<std::int32_t>(d, 13, mils(x1));
        putBytes<std::int32_t>(d, 17, mils(y1));
        putBytes<std::int32_t>(d, 21, mils(x2));
        putBytes<std::int32_t>(d, 25, mils(y2));
        putBytes<std::int32_t>(d, 29, mils(width));
        d.resize(49, '\0');
        return altiumBinary(4, {d});
    };
    // Rules: two bytes before each record.
    std::string rules;
    for (const std::string& r : {std::string("|RULEKIND=Clearance|NAME=Clearance|ENABLED=TRUE|PRIORITY=2|SCOPE1EXPRESSION=All|SCOPE2EXPRESSION=All|GAP=6mil"),
                                 std::string("|RULEKIND=Clearance|NAME=Wide|ENABLED=TRUE|PRIORITY=1|SCOPE1EXPRESSION=All|SCOPE2EXPRESSION=All|GAP=5mil"),
                                 std::string("|RULEKIND=Width|NAME=Width|ENABLED=TRUE|PRIORITY=2|SCOPE1EXPRESSION=All|SCOPE2EXPRESSION=All|MINLIMIT=5mil|PREFEREDWIDTH=8mil|MAXLIMIT=100mil"),
                                 std::string("|RULEKIND=Width|NAME=PWR|ENABLED=TRUE|PRIORITY=1|SCOPE1EXPRESSION=InNetClass('PWR')|SCOPE2EXPRESSION=All|MINLIMIT=8mil|PREFEREDWIDTH=30mil"),
                                 std::string("|RULEKIND=RoutingVias|NAME=Vias|ENABLED=TRUE|PRIORITY=1|SCOPE1EXPRESSION=All|SCOPE2EXPRESSION=All|WIDTH=20mil|HOLEWIDTH=10mil|MINWIDTH=16mil|MINHOLEWIDTH=8mil"),
                                 std::string("|RULEKIND=PlaneConnect|NAME=Planes|ENABLED=TRUE|PRIORITY=1|SCOPE1EXPRESSION=All|SCOPE2EXPRESSION=All|PLANECONNECTSTYLE=Direct"),
                                 std::string("|RULEKIND=HoleToHoleClearance|NAME=Holes|ENABLED=FALSE|PRIORITY=1|SCOPE1EXPRESSION=All|SCOPE2EXPRESSION=All|GAP=99mil")}) {
        rules += std::string(2, '\0') + altiumRecords({r});
    }
    // Two pours on the top: VCC poured first (index 1), GND after it, though written the other way round.
    const std::string polygons = altiumRecords({"|LAYER=TOP|POLYGONTYPE=Polygon|NET=0|POURINDEX=2|KIND0=0|VX0=1100mil|VY0=1100mil|KIND1=0|VX1=1900mil|VY1=1100mil|KIND2=0|VX2=1900mil|VY2=1400mil|KIND3=0|VX3=1100mil|VY3=1400mil",
                                                "|LAYER=TOP|POLYGONTYPE=Polygon|NET=1|POURINDEX=1|KIND0=0|VX0=1200mil|VY0=1200mil|KIND1=0|VX1=1300mil|VY1=1200mil|KIND2=0|VX2=1300mil|VY2=1300mil|KIND3=0|VX3=1200mil|VY3=1300mil"});
    const std::string file = compoundFile({{"Board6/Data", boardData},
                                           {"Nets6/Data", nets},
                                           {"Tracks6/Data", track(2, 1, 1100, 1200, 1500, 1200, 8) + track(39, 0xFFFF, 1500, 1000, 1500, 1500, 10)},
                                           {"Rules6/Data", rules},
                                           {"Classes6/Data", altiumRecords({"|KIND=0|NAME=PWR|M0=VCC"})},
                                           {"Polygons6/Data", polygons}});
    Board board;
    io::importAltiumBoard(file, board);
    CHECK(board.copperLayers == 4);
    REQUIRE(board.tracks.size() == 1);        // the split line is no copper
    CHECK(board.tracks[0].layer == 2);        // MID1 is the third layer from the top, under the plane
    // The plane: copper of GND over the whole of its layer, on the pads straight (PlaneConnect Direct).
    const auto plane = std::find_if(board.zones.begin(), board.zones.end(), [](const Zone& z) { return z.layer == 1; });
    REQUIRE(plane != board.zones.end());
    CHECK(board.nets[static_cast<std::size_t>(plane->net)].name == "GND");
    CHECK(plane->outline.empty());
    CHECK(plane->padConnection == Zone::PadConnection::Solid);
    // The pours in the order Altium pours them.
    REQUIRE(board.zones.size() == 3);
    CHECK(board.nets[static_cast<std::size_t>(board.zones[0].net)].name == "VCC");
    CHECK(board.nets[static_cast<std::size_t>(board.zones[1].net)].name == "GND");
    // The rules: the first by priority; a rule switched off counts for nothing.
    CHECK(board.rules.clearance == fromMm(0.127));
    CHECK(board.rules.trackWidth == fromMm(0.2032));
    CHECK(board.rules.minTrackWidth == fromMm(0.127));
    CHECK(board.rules.viaDiameter == fromMm(0.508));
    CHECK(board.rules.viaDrill == fromMm(0.254));
    CHECK(board.rules.minViaDiameter == fromMm(0.4064));
    CHECK(board.rules.minAnnularRing == 0);    // Altium has no ring rule here: no check
    CHECK(board.rules.holeToHole != fromMm(99 * 0.0254));
    REQUIRE(board.rules.classes.size() == 1);
    CHECK(board.rules.classes[0].name == "PWR");
    CHECK(board.rules.classes[0].trackWidth == fromMm(0.762));
    CHECK(board.rules.classes[0].patterns == std::vector<std::string>{"VCC"});

    // A project that names a board no longer there (renamed): the board beside it is taken, and said so.
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ctrlboard-altium-renamed";
    fs::remove_all(folder);
    fs::create_directories(folder);
    std::ofstream(folder / "ElkPi.PrjPcb", std::ios::binary) << "[Document1]\r\nDocumentPath=SikaRevC.PcbDoc\r\n";
    std::ofstream(folder / "ElkPi.PcbDoc", std::ios::binary) << file;
    io::KicadProjectReport report;
    const Board renamed = io::importAltiumProject((folder / "ElkPi.PrjPcb").string(), &report);
    CHECK(renamed.copperLayers == 4);
    CHECK(std::any_of(report.notes.begin(), report.notes.end(), [](const std::string& n) { return n.find("SikaRevC.PcbDoc") != std::string::npos; }));
    fs::remove_all(folder);
}

TEST_CASE("an Altium schematic comes over: parts with pins, wires, net labels and power ports") {
    // A resistor R1 at (100, 100) (tens of mils: 1000 mil) with pins left and right, a wire from its
    // right pin to a net label, and a ground port under its left pin.
    const std::string header = altiumRecords({
        "|HEADER=Protel for Windows - Schematic Capture Binary File Version 5.0|WEIGHT=10",
        "|RECORD=1|LIBREFERENCE=RES|CURRENTPARTID=1|PARTCOUNT=2|LOCATION.X=100|LOCATION.Y=100",   // 0
        "|RECORD=2|OWNERINDEX=0|OWNERPARTID=1|DESIGNATOR=1|NAME=1|PINLENGTH=20|PINCONGLOMERATE=2|LOCATION.X=90|LOCATION.Y=100|ELECTRICAL=4",
        "|RECORD=2|OWNERINDEX=0|OWNERPARTID=1|DESIGNATOR=2|NAME=2|PINLENGTH=20|PINCONGLOMERATE=0|LOCATION.X=110|LOCATION.Y=100|ELECTRICAL=4",
        "|RECORD=14|OWNERINDEX=0|OWNERPARTID=1|LOCATION.X=90|LOCATION.Y=96|CORNER.X=110|CORNER.Y=104",
        "|RECORD=34|OWNERINDEX=0|TEXT=R1",
        "|RECORD=41|OWNERINDEX=0|NAME=Comment|TEXT=4k7",
        "|RECORD=44|OWNERINDEX=0",   // 6
        "|RECORD=45|OWNERINDEX=6|MODELNAME=R0603|MODELTYPE=PCBLIB|ISCURRENT=T",
        "|RECORD=27|LOCATIONCOUNT=2|X1=130|Y1=100|X2=160|Y2=100",
        "|RECORD=25|TEXT=OUT|LOCATION.X=160|LOCATION.Y=100",
        "|RECORD=17|TEXT=GND|STYLE=4|ORIENTATION=3|LOCATION.X=70|LOCATION.Y=100",
        "|RECORD=4|TEXT=A note|LOCATION.X=50|LOCATION.Y=50",
    });
    const std::string file = compoundFile({{"FileHeader", header}});
    io::KicadProjectReport report;
    const Schematic sheet = io::importAltiumSchematic(file, &report);
    const SchSymbol* r1 = nullptr;
    for (const SchSymbol& s : sheet.symbols) {
        if (s.reference == "R1") r1 = &s;
    }
    REQUIRE(r1 != nullptr);
    CHECK(r1->value == "4k7");
    CHECK(r1->footprint == "R0603");
    CHECK(r1->symbol.prefix == "R");
    REQUIRE(r1->symbol.pins.size() == 2);
    REQUIRE(r1->symbol.graphics.size() == 1);
    // The pin's place where wires meet: its far end, 200 mil out from the body.
    CHECK(Point{r1->position.x + r1->symbol.pins[1].at.x, r1->position.y + r1->symbol.pins[1].at.y} == Point{fromMm(33.02), fromMm(25.4)});
    CHECK(r1->symbol.pins[1].angle == 180);
    CHECK(sheet.wires.size() == 1);
    REQUIRE(sheet.labels.size() == 1);
    CHECK(sheet.labels[0].net == "OUT");
    CHECK(sheet.texts.size() == 1);
    // The pin 2 is on the net OUT, pin 1 on GND by the power port under it.
    std::string net1, net2;
    for (const SchNet& net : findSchematicNets(sheet).nets) {
        for (const auto& [reference, pin] : net.pins) {
            if (reference == "R1" && pin == "1") net1 = net.name;
            if (reference == "R1" && pin == "2") net2 = net.name;
        }
    }
    CHECK(net2 == "OUT");
    CHECK(net1 == "GND");
    CHECK_THROWS(io::importAltiumSchematic(compoundFile({{"Other", "x"}})));
}

TEST_CASE("an Altium library comes over: footprints with their mask and paste openings, symbols with binary pins") {
    // A footprint as EPC draws it: two copper pads with their own margins set by hand, and besides them the
    // openings of the mask and the stencil as pads on those layers (solder-mask-defined pads), and an overlay line.
    const auto pad = [](const std::string& name, int layer, double x, double size, int shape, double paste, double mask, bool byHand) {
        std::string d;
        putBytes<std::uint8_t>(d, 0, static_cast<std::uint8_t>(layer));
        putBytes<std::uint16_t>(d, 7, 0xFFFF);
        putBytes<std::int32_t>(d, 13, mils(x));
        putBytes<std::int32_t>(d, 17, 0);
        putBytes<std::int32_t>(d, 21, mils(size));
        putBytes<std::int32_t>(d, 25, mils(size));
        putBytes<std::uint8_t>(d, 49, static_cast<std::uint8_t>(shape));
        putBytes<double>(d, 52, 0.0);
        putBytes<std::int32_t>(d, 86, mils(paste));
        putBytes<std::int32_t>(d, 90, mils(mask));
        putBytes<std::uint8_t>(d, 101, byHand ? 2 : 1);
        putBytes<std::uint8_t>(d, 102, byHand ? 2 : 1);
        d.resize(120, '\0');
        return altiumBinary(2, {std::string(1, static_cast<char>(name.size())) + name, "", "", "", d, ""});
    };
    std::string line;
    putBytes<std::uint8_t>(line, 0, 33);
    putBytes<std::int32_t>(line, 13, mils(-20));
    putBytes<std::int32_t>(line, 17, mils(10));
    putBytes<std::int32_t>(line, 21, mils(20));
    putBytes<std::int32_t>(line, 25, mils(10));
    putBytes<std::int32_t>(line, 29, mils(5));
    line.resize(49, '\0');
    const std::string name = "BUMP2";
    std::string data(4, '\0');
    putBytes<std::uint32_t>(data, 0, static_cast<std::uint32_t>(name.size() + 1));
    data += static_cast<char>(name.size()) + name;
    data += pad("1", 1, -10, 16, 1, -20, -5, true) + pad("2", 1, 10, 16, 1, -20, -5, true) +
            pad("", 37, -10, 12, 1, 0, 0, false) + pad("", 37, 10, 12, 1, 0, 0, false) + pad("", 35, -10, 12, 1, 0, 0, false) + altiumBinary(4, {line});
    const std::string pcbLib = compoundFile({{"Library/Data", altiumRecords({"|HEADER=PCB 6.0 Binary Library File"})},
                                             {"BUMP2/Parameters", altiumRecords({"|PATTERN=BUMP2|HEIGHT=25mil"})},
                                             {"BUMP2/Data", data},
                                             {"FileVersionInfo/Data", altiumRecords({"|COUNT=1"})}});
    io::KicadProjectReport report;
    const io::AltiumLibrary footprints = io::importAltiumLibrary(pcbLib, &report);
    REQUIRE(footprints.footprints.size() == 1);
    CHECK(footprints.symbols.empty());
    const Footprint& bump = footprints.footprints[0];
    CHECK(bump.name == "BUMP2");
    REQUIRE(bump.pads.size() == 2);   // the openings are no pads
    CHECK(bump.pads[0].type == PadType::Smd);
    CHECK(bump.pads[0].shape == PadShape::Circle);
    CHECK(bump.pads[0].offset == Point{-fromMm(0.254), 0});
    // The pad's own margins: the mask 5 mil inside the copper, no paste of its own (20 mil inside).
    CHECK(bump.pads[0].maskExpansion == -fromMm(0.127));
    CHECK(bump.pads[0].pasteShrink == fromMm(0.508));
    // The openings drawn on the mask (two) and the stencil (one), the overlay line, the courtyard.
    const auto on = [&](DrawLayer layer) {
        return std::count_if(bump.graphics.begin(), bump.graphics.end(), [&](const FootprintGraphic& g) { return g.layer == layer; });
    };
    CHECK(on(DrawLayer::Mask) == 2);
    CHECK(on(DrawLayer::Paste) == 1);
    CHECK(on(DrawLayer::Silkscreen) == 1);
    CHECK(on(DrawLayer::Courtyard) == 1);

    // A symbol: its pins are binary records (the length with a 1 in its top byte), the rest text records.
    const auto binaryPin = [](const std::string& number, const std::string& pinName, int x, int y, int way) {
        std::string d;
        putBytes<std::int32_t>(d, 0, 2);
        putBytes<std::int16_t>(d, 5, 1);
        d.resize(12, '\0');
        d += '\0';            // no description
        d += '\0';
        d += static_cast<char>(4);                     // passive
        d += static_cast<char>(way);
        putBytes<std::int16_t>(d, d.size(), 10);       // 100 mil long
        putBytes<std::int16_t>(d, d.size(), static_cast<std::int16_t>(x));
        putBytes<std::int16_t>(d, d.size(), static_cast<std::int16_t>(y));
        putBytes<std::int32_t>(d, d.size(), 0);
        d += static_cast<char>(pinName.size()) + pinName;
        d += static_cast<char>(number.size()) + number;
        d += '\0';
        std::string out(4, '\0');
        putBytes<std::uint32_t>(out, 0, static_cast<std::uint32_t>(d.size()) | (1u << 24));
        return out + d;
    };
    const std::string q = altiumRecords({"|RECORD=1|LibReference=Q1|ComponentDescription=40V 88A|PartCount=2|CurrentPartId=1",
                                         "|RECORD=13|OwnerPartId=1|Location.X=-10|Corner.X=10"}) +
                          binaryPin("1", "G", -20, 0, 2) + binaryPin("2", "D", 0, 20, 1) + binaryPin("3", "S", 0, -20, 3) +
                          binaryPin("4", "S", 0, -20, 3) +   // a second source bump on the first
                          altiumRecords({"|RECORD=34|OwnerPartId=-1|Text=Q?|Name=Designator",
                                         "|RECORD=41|OwnerPartId=-1|Text=EPC|Name=MFG", "|RECORD=41|OwnerPartId=-1|Text==MFGPN|Name=Comment",
                                         "|RECORD=44", "|RECORD=45|ModelName=BUMP2|ModelType=PCBLIB|IsCurrent=T"});
    const io::AltiumLibrary symbols = io::importAltiumLibrary(compoundFile({{"FileHeader", altiumRecords({"|HEADER=Protel for Windows - Schematic Library Editor Binary File Version 5.0"})},
                                                                           {"Q1/Data", q}}));
    REQUIRE(symbols.symbols.size() == 1);
    const SymbolDef& fet = symbols.symbols[0];
    CHECK(fet.name == "Q1");
    CHECK(fet.prefix == "Q");
    CHECK(fet.footprint == "BUMP2");
    CHECK(fet.fields.at("description") == "40V 88A");
    CHECK(fet.fields.at("manufacturer") == "EPC");
    REQUIRE(fet.pins.size() == 4);
    CHECK_FALSE(fet.pins[2].hidden);
    CHECK(fet.pins[3].hidden);   // stacked on pin 3: joins there unseen
    // The gate points left from (-200 mil, 0): wires join it 100 mil further out, and it looks right at the body.
    CHECK(fet.pins[0].name == "G");
    CHECK(fet.pins[0].number == "1");
    CHECK(fet.pins[0].at == Point{-fromMm(7.62), 0});
    CHECK(fet.pins[0].angle == 0);
    CHECK(fet.pins[0].type == PinType::Passive);
    CHECK(fet.pins[1].at == Point{0, fromMm(7.62)});
    CHECK(fet.pins[2].at == Point{0, -fromMm(7.62)});
    CHECK(fet.graphics.size() == 1);
    CHECK_THROWS(io::importAltiumLibrary("not a library"));
}

TEST_CASE("A KiCad footprint keeps the margins of its pads and the openings it draws on the mask and paste layers") {
    const Footprint footprint = io::importKicadFootprint(R"((footprint "Bumps" (layer "F.Cu")
  (pad "1" smd roundrect (at -0.5 0) (size 0.4 0.4) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.15)
    (solder_mask_margin -0.135) (solder_paste_margin -0.475))
  (pad "2" smd rect (at 0.5 0) (size 0.4 0.4) (layers "F.Cu"))
  (fp_poly (pts (xy -0.65 -0.15) (xy -0.35 -0.15) (xy -0.35 0.15) (xy -0.65 0.15)) (stroke (width 0) (type solid)) (fill solid) (layer "F.Mask"))
  (fp_circle (center -0.5 0) (end -0.38 0) (stroke (width 0) (type solid)) (fill solid) (layer "F.Paste"))
))");
    REQUIRE(footprint.pads.size() == 2);
    CHECK(footprint.pads[0].maskExpansion == -fromMm(0.135));
    CHECK(footprint.pads[0].pasteShrink == fromMm(0.475));
    CHECK_FALSE(footprint.pads[0].noPaste);
    // A pad without mask or paste layers has no opening of its own.
    CHECK(footprint.pads[1].noPaste);
    REQUIRE(footprint.pads[1].maskExpansion);
    CHECK(*footprint.pads[1].maskExpansion <= -fromMm(0.4));
    CHECK(std::count_if(footprint.graphics.begin(), footprint.graphics.end(), [](const FootprintGraphic& g) { return g.layer == DrawLayer::Mask; }) == 1);
    CHECK(std::count_if(footprint.graphics.begin(), footprint.graphics.end(), [](const FootprintGraphic& g) { return g.layer == DrawLayer::Paste; }) == 1);
}

TEST_CASE("A KiCad pad without copper is the opening it stands for, not copper", "[io][layers]") {
    // OpenESC: the stencil under a large pad split into four windows, pads on F.Paste alone; and a mask
    // opening as a pad on F.Mask alone. Kept as pads they were copper - shorts and thousands of DRC errors.
    const Footprint footprint = io::importKicadFootprint(R"((footprint "PowerDI"
  (pad "3" smd rect (at 0.455 0) (size 1.71 2.37) (layers "F.Cu" "F.Mask"))
  (pad "" smd roundrect (at 0.02 -0.565 90) (size 0.6 1) (layers "F.Paste") (roundrect_rratio 0.25) (solder_paste_margin_ratio -0.2))
  (pad "" smd rect (at 2 0) (size 1 1) (layers "F.Mask") (solder_mask_margin 0.05))
  (pad "" smd rect (at -2 0) (size 1 1) (layers "*.Paste"))
))");
    REQUIRE(footprint.pads.size() == 1);
    CHECK(footprint.pads[0].name == "3");
    const auto on = [&](DrawLayer layer, bool back) {
        std::vector<const FootprintGraphic*> found;
        for (const FootprintGraphic& g : footprint.graphics) {
            if (g.layer == layer && g.back == back && g.kind == FootprintGraphic::Kind::Polygon && g.filled) found.push_back(&g);
        }
        return found;
    };
    REQUIRE(on(DrawLayer::Paste, false).size() == 2);
    CHECK(on(DrawLayer::Paste, true).size() == 1);
    REQUIRE(on(DrawLayer::Mask, false).size() == 1);
    // The window: turned by 90 degrees and smaller by a fifth of its short side all round (0.6 - 2 * 0.12).
    const auto box = [](const FootprintGraphic& g) {
        Coord left = g.points[0].x, right = left, low = g.points[0].y, high = low;
        for (Point p : g.points) left = std::min(left, p.x), right = std::max(right, p.x), low = std::min(low, p.y), high = std::max(high, p.y);
        return std::array<Coord, 4>{left, right, low, high};
    };
    const auto window = box(*on(DrawLayer::Paste, false)[0]);
    CHECK(std::abs((window[1] - window[0]) - fromMm(1 - 0.24)) <= 2);
    CHECK(std::abs((window[3] - window[2]) - fromMm(0.6 - 0.24)) <= 2);
    CHECK(std::abs((window[0] + window[1]) / 2 - fromMm(0.02)) <= 2);
    CHECK(std::abs((window[2] + window[3]) / 2 - fromMm(0.565)) <= 2);
    const auto opening = box(*on(DrawLayer::Mask, false)[0]);
    CHECK(std::abs((opening[1] - opening[0]) - fromMm(1.1)) <= 2);
}

TEST_CASE("The design rules of a KiCad board come over: KiCad 5 in the board, KiCad 6 and later in the project", "[io]") {
    // Without them a drone board of 0.09 mm tracks and 0.35 mm vias had thousands of findings against
    // the rules of ctrlBOARD.
    const std::string five = R"((kicad_pcb (version 20171130)
      (setup (trace_min 0.15) (via_min_size 0.45) (via_min_drill 0.25) (uvias_allowed no) (uvia_size 0.3) (uvia_drill 0.1))
      (net 0 "") (net 1 "VBUS") (net 2 "GND")
      (net_class Default "" (clearance 0.15) (trace_width 0.2) (via_dia 0.6) (via_drill 0.3) (add_net GND))
      (net_class Power "" (clearance 0.3) (trace_width 0.8) (via_dia 0.9) (via_drill 0.5) (add_net VBUS))
      (gr_rect (start 0 0) (end 20 10) (layer "Edge.Cuts"))))";
    Board old;
    io::importKicadBoard(five, old);
    CHECK(old.rules.minTrackWidth == fromMm(0.15));
    CHECK(old.rules.minViaDiameter == fromMm(0.45));
    CHECK(old.rules.minViaDrill == fromMm(0.25));
    CHECK(old.rules.minAnnularRing == fromMm(0.1));
    CHECK(old.rules.microViaDiameter == 0);
    CHECK(old.rules.clearance == fromMm(0.15));
    CHECK(old.rules.trackWidth == fromMm(0.2));
    CHECK(old.rules.viaDiameter == fromMm(0.6));
    REQUIRE(old.rules.classes.size() == 1);
    CHECK(old.rules.classes[0].name == "Power");
    CHECK(old.rules.classes[0].trackWidth == fromMm(0.8));
    CHECK(old.rules.classes[0].patterns == std::vector<std::string>{"VBUS"});

    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ctrlboard-kicad-rules";
    fs::remove_all(folder);
    fs::create_directories(folder);
    std::ofstream(folder / "esc.kicad_pcb") << R"((kicad_pcb (version 20240108) (net 0 "") (net 1 "VBUS") (net 2 "MOTOR_A")
      (gr_rect (start 0 0) (end 20 20) (layer "Edge.Cuts"))))";
    std::ofstream(folder / "esc.kicad_pro") << R"({"board": {"design_settings": {"rules": {
        "min_clearance": 0.09, "min_track_width": 0.09, "min_via_diameter": 0.35, "min_via_annular_width": 0.075,
        "min_through_hole_diameter": 0.2, "min_hole_to_hole": 0.2, "min_hole_clearance": 0.2, "min_copper_edge_clearance": 0.2,
        "min_silk_clearance": 0.0}}},
      "net_settings": {"classes": [
        {"name": "Default", "clearance": 0.09, "track_width": 0.09, "via_diameter": 0.45, "via_drill": 0.3},
        {"name": "Motor", "clearance": 0.2, "track_width": 0.5, "via_diameter": 0.6, "via_drill": 0.3}],
        "netclass_patterns": [{"netclass": "Motor", "pattern": "MOTOR_*"}]}})";
    const Board board = io::importKicadProject((folder / "esc.kicad_pro").string());
    CHECK(board.rules.clearance == fromMm(0.09));
    CHECK(board.rules.trackWidth == fromMm(0.09));
    CHECK(board.rules.viaDiameter == fromMm(0.45));
    CHECK(board.rules.minViaDiameter == fromMm(0.35));
    CHECK(board.rules.minAnnularRing == fromMm(0.075));
    CHECK(board.rules.minHole == fromMm(0.2));
    CHECK(board.rules.holeToHole == fromMm(0.2));
    CHECK(board.rules.edgeClearance == fromMm(0.2));
    CHECK(board.rules.silkClearance == 0);
    REQUIRE(board.rules.classes.size() == 1);
    CHECK(board.rules.classes[0].patterns == std::vector<std::string>{"MOTOR_*"});
    CHECK(board.rules.classes[0].trackWidth == fromMm(0.5));
    fs::remove_all(folder);
}

TEST_CASE("What a KiCad project ignores or found in order is not reported anew", "[io][drc]") {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ctrlboard-kicad-severities";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto part = [](const std::string& reference, const std::string& number, double x, double y) {
        const std::string at = std::to_string(x) + " " + std::to_string(y);
        return "(footprint \"L:P\" (layer \"F.Cu\") (uuid \"" + number + "\") (at " + at + ") (property \"Reference\" \"" + reference + "\" (at 0 0) (layer \"F.SilkS\"))"
               " (fp_rect (start -2 -2) (end 2 2) (layer \"F.CrtYd\") (stroke (width 0.05) (type solid)))"
               " (pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\")))";
    };
    std::ofstream(folder / "p.kicad_pcb") << "(kicad_pcb (version 20240108) (net 0 \"\") (net 1 \"A\") (gr_rect (start 100 50) (end 140 80) (layer \"Edge.Cuts\"))"
        << part("R1", "aaaa", 110, 60) << part("R2", "bbbb", 113, 60) << part("R3", "cccc", 130, 60) << part("R4", "dddd", 133, 60)
        << "(segment (start 105 75) (end 110 75) (width 0.25) (layer \"F.Cu\") (net 1))"
        << "(segment (start 120 75) (end 125 75) (width 0.25) (layer \"F.Cu\") (net 1)))";
    std::ofstream(folder / "p.kicad_pro") << R"({"board": {"design_settings": {
        "rule_severities": {"courtyards_overlap": "warning", "track_dangling": "error", "silk_over_copper": "ignore"},
        "drc_exclusions": ["courtyards_overlap|111500000|60000000|aaaa|bbbb", ["track_dangling|105000000|75000000|x|0", "looked at"],
                           "clearance|1|2|aaaa|bbbb"]}}})";
    io::KicadProjectReport told;
    const Board board = io::importKicadProject((folder / "p.kicad_pro").string(), &told);
    int yards = 0, ends = 0;
    for (const auto& violation : ctrlboard::drc::check(board).violations) {
        if (violation.type == "courtyard_overlap") {
            ++yards;
            CHECK(violation.severity == Severity::Warning);
            CHECK(violation.message.find("R3") != std::string::npos);
        } else if (violation.type == "dangling_track") {
            ++ends;
            CHECK(violation.severity == Severity::Error);
        }
    }
    CHECK(yards == 1);
    CHECK(ends == 3);   // four ends, one of them listed
    CHECK(board.rules.severity.at("silk_over_pad") == Severity::Ignore);
    CHECK(std::count_if(told.notes.begin(), told.notes.end(), [](const std::string& note) { return note.find("the KiCad project") != std::string::npos; }) == 2);
    fs::remove_all(folder);
}

TEST_CASE("A track that ends in the poured copper of its net ends on something", "[drc]") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int ground = board.addNet("GND");
    Track stub;
    stub.net = ground, stub.a = {fromMm(10), fromMm(10)}, stub.b = {fromMm(14), fromMm(10)}, stub.width = fromMm(0.3);
    board.tracks.push_back(stub);
    const auto ends = [&] {
        const auto report = ctrlboard::drc::check(board);
        return std::count_if(report.violations.begin(), report.violations.end(), [](const auto& violation) { return violation.type == "dangling_track"; });
    };
    CHECK(ends() == 2);
    Zone pour;
    pour.net = ground, pour.layer = 0;
    board.zones.push_back(pour);
    ctrlboard::core::fillZones(board);
    REQUIRE_FALSE(board.zones[0].fill.empty());
    CHECK(ends() == 0);
}

TEST_CASE("Copper layers that KiCad 5 let the maker rename keep their tracks and pours", "[io][layers]") {
    // VESC 4.12: (1 GND signal) and (2 GND2 signal) are the inner layers. Taken by a name ending in
    // .Cu alone, the board had two layers and the inner tracks lay on the top - 1261 shorts.
    const std::string text = R"((kicad_pcb (version 4)
      (layers (0 F.Cu signal) (1 GND signal hide) (2 GND2 power) (31 B.Cu signal) (44 Edge.Cuts user))
      (net 0 "") (net 1 GND) (net 2 VCC)
      (gr_line (start 0 0) (end 20 0) (layer Edge.Cuts) (width 0.1))
      (gr_line (start 20 0) (end 20 10) (layer Edge.Cuts) (width 0.1))
      (gr_line (start 20 10) (end 0 10) (layer Edge.Cuts) (width 0.1))
      (gr_line (start 0 10) (end 0 0) (layer Edge.Cuts) (width 0.1))
      (segment (start 2 2) (end 8 2) (width 0.25) (layer GND) (net 1))
      (segment (start 2 4) (end 8 4) (width 0.25) (layer GND2) (net 2))
      (segment (start 2 6) (end 8 6) (width 0.25) (layer B.Cu) (net 2))
      (zone (net 1) (net_name GND) (layer GND2) (hatch edge 0.5) (polygon (pts (xy 1 1) (xy 19 1) (xy 19 9) (xy 1 9))))))";
    Board board;
    io::importKicadBoard(text, board);
    CHECK(board.copperLayers == 4);
    REQUIRE(board.tracks.size() == 3);
    CHECK(board.tracks[0].layer == 1);
    CHECK(board.tracks[1].layer == 2);
    CHECK(board.tracks[2].layer == 3);
    REQUIRE(board.zones.size() == 1);
    CHECK(board.zones[0].layer == 2);
}

TEST_CASE("Pads of a footprint with the same number share the net KiCad gave one of them", "[io]") {
    // Hades: a mounting hole with a ring of vias, all pads "1", the net GND written on one only.
    const std::string text = R"((kicad_pcb (version 20171130)
      (net 0 "") (net 1 GND)
      (module MountingHole_3.2mm_M3_Pad_Via (layer F.Cu) (at 10 10)
        (fp_text reference H1 (at 0 0) (layer F.SilkS))
        (pad 1 thru_hole circle (at 0 0) (size 6.4 6.4) (drill 3.2) (layers *.Cu *.Mask) (net 1 GND))
        (pad 1 thru_hole circle (at 2.4 0) (size 0.8 0.8) (drill 0.5) (layers *.Cu *.Mask))
        (pad 2 thru_hole circle (at 0 2.4) (size 0.8 0.8) (drill 0.5) (layers *.Cu *.Mask)))))";
    Board board;
    io::importKicadBoard(text, board);
    REQUIRE(board.footprints.size() == 1);
    REQUIRE(board.footprints[0].pads.size() == 3);
    CHECK(board.footprints[0].pads[1].net == board.footprints[0].pads[0].net);
    CHECK(board.footprints[0].pads[0].net > 0);
    CHECK(board.footprints[0].pads[2].net == 0);  // another number keeps no net
}

TEST_CASE("a file is saved whole or not at all, also in a folder named with diacritics") {
    namespace fs = std::filesystem;
    // Written as the program keeps paths: UTF-8 (on Windows the manifest makes the narrow functions take it).
    const std::string folder = (fs::temp_directory_path() / "ctrlboard-saving").string() + "/Pavol Krn\xC3\xA1\xC4\x8D";
    fs::remove_all(fs::path(folder).parent_path());
    fs::create_directories(fs::path(folder));
    const std::string path = folder + "/doska \xC5\xA1\xC4\xBE.ctrlboard";

    using namespace ctrlboard;
    core::Board board;
    board.name = "Doska";
    board.setRectangularOutline(core::fromMm(30), core::fromMm(20));
    io::saveBoard(board, path);
    REQUIRE(io::loadBoard(path).name == "Doska");
    // Saved again over it: the new text is there and nothing is left beside it.
    board.name = "Doska 2";
    io::saveBoard(board, path);
    CHECK(io::loadBoard(path).name == "Doska 2");
    CHECK(!fs::exists(fs::path(path + ".saving")));
    int files = 0;
    for (const auto& entry : fs::directory_iterator(fs::path(folder))) files += entry.is_regular_file() ? 1 : 0;
    CHECK(files == 1);

#ifndef _WIN32
    // A file only to be read is not written over, and stays as it was.
    {
        fs::permissions(fs::path(path), fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
        board.name = "Doska 3";
        CHECK_THROWS(io::saveBoard(board, path));
        CHECK(io::loadBoard(path).name == "Doska 2");
        fs::permissions(fs::path(path), fs::perms::owner_write, fs::perm_options::add);
    }
    // A link stays a link: the file it points to gets the text.
    const std::string link = folder + "/link.ctrlboard";
    fs::create_symlink(fs::path(path).filename(), fs::path(link));
    board.name = "Cez odkaz";
    io::saveBoard(board, link);
    CHECK(fs::is_symlink(fs::path(link)));
    CHECK(io::loadBoard(path).name == "Cez odkaz");
#endif
    // Into a folder that is not there: an error, and no file.
    CHECK_THROWS(io::saveBoard(board, folder + "/nie je/doska.ctrlboard"));
    fs::remove_all(fs::path(folder).parent_path());
}

TEST_CASE("the cheapest purchase takes quantity discounts, the minimum, the step and the stock into account") {
    using namespace ctrlboard::core;
    Offer offer;
    offer.breaks = {{1, 0.10}, {100, 0.08}, {1000, 0.05}};
    // 90 at 0.10 is 9.00; 100 at 0.08 is 8.00: 100 are bought.
    std::optional<Purchase> bought = cheapestPurchase(offer, 90);
    REQUIRE(bought);
    CHECK(bought->quantity == 100);
    CHECK(bought->unitPrice == Catch::Approx(0.08));
    CHECK(bought->total == Catch::Approx(8.0));
    CHECK(bought->priceFrom == 100);
    CHECK(bought->moreForLess);
    // 50 at 0.10 is 5.00, less than 100 at 0.08: 50.
    bought = cheapestPurchase(offer, 50);
    CHECK(bought->quantity == 50);
    CHECK(!bought->moreForLess);
    // 700 at 0.08 is 56.00, 1000 at 0.05 is 50.00: 1000.
    CHECK(cheapestPurchase(offer, 700)->quantity == 1000);
    // 600 at 0.08 is 48.00: kept.
    CHECK(cheapestPurchase(offer, 600)->quantity == 600);
    // The minimum and the step (a reel of 4000, sold by 4000).
    Offer reel;
    reel.minimum = 4000;
    reel.multiple = 4000;
    reel.breaks = {{4000, 0.004}, {12000, 0.003}};
    bought = cheapestPurchase(reel, 10);
    CHECK(bought->quantity == 4000);
    CHECK(!bought->moreForLess);
    CHECK(cheapestPurchase(reel, 4001)->quantity == 8000);
    CHECK(cheapestPurchase(reel, 9000)->quantity == 12000);   // 9000 rounded up to the step is 12000, already the cheaper break
    // The first break above one piece: fewer cannot be bought.
    Offer tens;
    tens.breaks = {{10, 1.0}};
    CHECK(cheapestPurchase(tens, 3)->quantity == 10);
    // Out of stock above 95 pieces: the 100 that would be cheaper cannot be had, 90 at 0.10 are bought.
    offer.stock = 95;
    bought = cheapestPurchase(offer, 90);
    CHECK(bought->quantity == 90);
    CHECK(!bought->shortOfStock);
    // Fewer in stock than needed: bought all the same, marked.
    offer.stock = 20;
    bought = cheapestPurchase(offer, 50);
    CHECK(bought->quantity == 50);
    CHECK(bought->shortOfStock);
    // Nothing needed, no prices: nothing.
    CHECK(!cheapestPurchase(offer, 0));
    CHECK(!cheapestPurchase(Offer{}, 5));
}

TEST_CASE("a board is costed from the offers kept with it, line by line, at the cheapest supplier") {
    using namespace ctrlboard;
    core::Board board;
    board.setRectangularOutline(core::fromMm(30), core::fromMm(20));
    const auto part = [&](const std::string& reference, const std::string& value, const std::string& mpn, const std::string& sku = {}) {
        core::Footprint footprint = core::basicFootprints().at("R_0603");
        footprint.reference = reference;
        footprint.value = value;
        if (!mpn.empty()) footprint.fields["mpn"] = mpn;
        if (!sku.empty()) footprint.fields["supplier_pn"] = sku;
        board.footprints.push_back(footprint);
    };
    for (int i = 1; i <= 9; ++i) part("R" + std::to_string(i), "10k", "RC0603FR-0710KL");
    part("R10", "1k", "", "C21190");
    part("R11", "4k7", "");
    part("R12", "2k2", "NOPE-1");
    part("R13", "10k", "RC0603FR-0710KL");
    board.footprints.back().doNotPlace = true;   // not placed: not bought

    core::Offer mouser;
    mouser.mpn = "RC0603FR-0710KL";
    mouser.supplier = "Mouser";
    mouser.sku = "603-RC0603FR-0710KL";
    mouser.stock = 100000;
    mouser.breaks = {{1, 0.09}, {10, 0.019}, {100, 0.008}};
    core::Offer tme = mouser;
    tme.supplier = "TME";
    tme.currency = "PLN";
    tme.breaks = {{1, 0.30}, {100, 0.02}};
    core::Offer lcsc;
    lcsc.mpn = "0603WAF1001T5E";
    lcsc.sku = "C21190";
    lcsc.supplier = "LCSC";
    lcsc.currency = "USD";
    lcsc.minimum = 100;
    lcsc.multiple = 100;
    lcsc.breaks = {{100, 0.0011}, {1000, 0.0007}};
    board.offers = {mouser, tme, lcsc};

    // Kept in the file.
    const core::Board read = io::readBoard(io::writeBoard(board));
    REQUIRE(read.offers.size() == 3);
    CHECK(read.offers[1].currency == "PLN");
    CHECK(read.offers[2].minimum == 100);
    CHECK(read.offers[2].breaks[1].quantity == 1000);
    CHECK(read.offers[0].stock == 100000);

    core::CostOptions options;
    options.boards = 10;
    options.rates = {{"USD", 0.9}};   // no rate for PLN: TME is left out
    const core::BomCost cost = io::costBom(read, read.offers, options);
    REQUIRE(cost.lines.size() == 4);   // 10k, 1k, 4k7, 2k2; the 10k not placed left out
    const core::CostLine& tenK = cost.lines[0];
    CHECK(tenK.perBoard == 9);
    CHECK(tenK.needed == 90);
    REQUIRE(tenK.purchase);
    CHECK(tenK.offer->supplier == "Mouser");
    CHECK(tenK.purchase->quantity == 100);   // 90 x 0.019 = 1.71 > 100 x 0.008 = 0.80
    CHECK(tenK.total == Catch::Approx(0.80));
    const core::CostLine& oneK = cost.lines[1];
    CHECK(oneK.offer->supplier == "LCSC");   // by the supplier's number
    CHECK(oneK.purchase->quantity == 100);   // 10 needed, sold by 100
    CHECK(oneK.total == Catch::Approx(100 * 0.0011 * 0.9));
    CHECK(cost.lines[2].note == "no part number (field mpn or supplier_pn)");
    CHECK(cost.lines[3].note == "no offer for this part");
    CHECK(cost.priced == 2);
    CHECK(cost.unpriced == 2);
    CHECK(cost.total == Catch::Approx(0.80 + 0.099));
    CHECK(cost.perBoard == Catch::Approx((0.80 + 0.099) / 10));
    // With a rate for PLN, TME's 100 x 0.02 PLN = 2 PLN = 0.47 EUR is cheaper than Mouser's 0.80 EUR.
    options.rates["PLN"] = 0.235;
    CHECK(io::costBom(read, read.offers, options).lines[0].offer->supplier == "TME");
    // Spares: 5 % more, at least 5 more pieces a line.
    options.sparePercent = 5;
    options.spareMinimum = 5;
    const core::BomCost spared = io::costBom(read, read.offers, options);
    CHECK(spared.lines[0].needed == 90 + 5);   // 5 % of 90 is 4.5 -> 5
    CHECK(spared.lines[1].needed == 10 + 5);

    const std::string table = io::bomCostCsv(cost);
    CHECK(table.find("1,R1 R2 R3 R4 R5 R6 R7 R8 R9,10k,R_0603") != std::string::npos);
    CHECK(table.find("Mouser,603-RC0603FR-0710KL,100,100,0.0080,0.8000,EUR,100000,more pieces bought: they cost less in all") != std::string::npos);
    CHECK(table.find(",Total for 10 boards,") != std::string::npos);
    CHECK(table.find("2 lines without a price") != std::string::npos);
}

TEST_CASE("offers are read from a table of any supplier and from Mouser's answer, prices as they write them") {
    using namespace ctrlboard;
    CHECK(io::readPrice("0,09 €") == Catch::Approx(0.09));
    CHECK(io::readPrice("$1,234.56") == Catch::Approx(1234.56));
    CHECK(io::readPrice("1.234,56 EUR") == Catch::Approx(1234.56));
    CHECK(io::readPrice("0.0123") == Catch::Approx(0.0123));
    CHECK(io::readPrice("1,234,567") == Catch::Approx(1234567));
    CHECK(io::readPrice("12") == Catch::Approx(12));
    CHECK(io::readPrice("n/a") == -1);

    // As offersCsv writes them, and back.
    core::Offer offer;
    offer.supplier = "TME";
    offer.sku = "RC0603FR-10K";
    offer.mpn = "RC0603FR-0710KL";
    offer.currency = "PLN";
    offer.stock = 5000;
    offer.minimum = 10;
    offer.multiple = 10;
    offer.url = "https://www.tme.eu/x";
    offer.fetched = "2026-12-14";
    offer.breaks = {{10, 0.3}, {100, 0.02}, {1000, 0.012}};
    const std::vector<core::Offer> again = io::offersFromCsv(io::offersCsv({offer}));
    REQUIRE(again.size() == 1);
    CHECK(again[0].supplier == "TME");
    CHECK(again[0].mpn == "RC0603FR-0710KL");
    CHECK(again[0].stock == 5000);
    CHECK(again[0].multiple == 10);
    REQUIRE(again[0].breaks.size() == 3);
    CHECK(again[0].breaks[2].quantity == 1000);
    CHECK(again[0].breaks[2].unitPrice == Catch::Approx(0.012));

    // A sheet made by hand in a spreadsheet: semicolons, decimal commas, columns in another order, a row
    // without a price and one without a part number.
    std::vector<int> skipped;
    const std::vector<core::Offer> sheet = io::offersFromCsv(
        "MPN;Supplier;Currency;Qty 1;Price 1;Qty 2;Price 2\n"
        "GRM188R71H104KA93D;TME;EUR;10;0,0123;100;0,0062\n"
        "NO-PRICE;TME;EUR;;;;\n"
        ";TME;EUR;1;0,5;;\n",
        &skipped);
    REQUIRE(sheet.size() == 1);
    CHECK(sheet[0].mpn == "GRM188R71H104KA93D");
    CHECK(sheet[0].breaks[1].unitPrice == Catch::Approx(0.0062));
    CHECK(sheet[0].stock == -1);
    CHECK(skipped == std::vector<int>{3, 4});

    // Mouser's search answer, prices written for a European reader.
    const std::string answer = R"({"Errors":[],"SearchResults":{"NumberOfResult":1,"Parts":[{
        "Availability":"125000 In Stock","AvailabilityInStock":"125000","Manufacturer":"YAGEO",
        "ManufacturerPartNumber":"RC0603FR-0710KL","Min":"1","Mult":"1","MouserPartNumber":"603-RC0603FR-0710KL",
        "PriceBreaks":[{"Quantity":1,"Price":"0,09 €","Currency":"EUR"},{"Quantity":10,"Price":"0,019 €","Currency":"EUR"},
                       {"Quantity":100,"Price":"0,008 €","Currency":"EUR"}],
        "ProductDetailUrl":"https://eu.mouser.com/ProductDetail/603-RC0603FR-0710KL"},
        {"ManufacturerPartNumber":"OBSOLETE-1","MouserPartNumber":"1-X","PriceBreaks":[]}]}})";
    const std::vector<core::Offer> mouser = io::offersFromMouser(answer, "2026-12-14");
    REQUIRE(mouser.size() == 1);   // the part without prices is left out
    CHECK(mouser[0].supplier == "Mouser");
    CHECK(mouser[0].sku == "603-RC0603FR-0710KL");
    CHECK(mouser[0].stock == 125000);
    CHECK(mouser[0].currency == "EUR");
    CHECK(mouser[0].fetched == "2026-12-14");
    REQUIRE(mouser[0].breaks.size() == 3);
    CHECK(mouser[0].breaks[2].unitPrice == Catch::Approx(0.008));
    CHECK(io::offersFromMouser("not json", "x").empty());
}

TEST_CASE("A KiCad library kept as a folder of symbol files is read as one, a symbol extending one in another file") {
    const std::string parent = R"KICAD((kicad_symbol_lib (version 20251024)
  (symbol "STM32G030C_6-8_Tx" (property "Reference" "U" (at 0 0 0)) (property "Value" "STM32G030C_6-8_Tx" (at 0 0 0))
    (property "Footprint" "Package_QFP:LQFP-48_7x7mm_P0.5mm" (at 0 0 0))
    (symbol "STM32G030C_6-8_Tx_0_1" (rectangle (start -10 10) (end 10 -10) (stroke (width 0.254)) (fill (type background))))
    (symbol "STM32G030C_6-8_Tx_1_1"
      (pin power_in line (at 0 12.7 270) (length 2.54) (name "VDD" (effects (font (size 1.27 1.27)))) (number "1" (effects (font (size 1.27 1.27)))))
      (pin bidirectional line (at -12.7 0 0) (length 2.54) (name "PA0" (effects (font (size 1.27 1.27)))) (number "2" (effects (font (size 1.27 1.27))))))))
)KICAD";
    const std::string derived = R"KICAD((kicad_symbol_lib (version 20251024)
  (symbol "STM32G030C6Tx" (extends "STM32G030C_6-8_Tx") (property "Reference" "U" (at 0 0 0)) (property "Value" "STM32G030C6Tx" (at 0 0 0))
    (property "Datasheet" "https://www.st.com/resource/en/datasheet/stm32g030c6.pdf" (at 0 0 0)))
)
)KICAD";
    // Read file by file, the derived symbol has nothing to draw; read as a folder, it has its parent's pins.
    const auto alone = ctrlboard::io::importKicadSymbols(derived);
    REQUIRE(alone.size() == 1);
    CHECK(alone[0].pins.empty());
    const auto folder = ctrlboard::io::importKicadSymbolFolder({derived, parent});
    REQUIRE(folder.size() == 2);
    const auto found = std::find_if(folder.begin(), folder.end(), [](const auto& s) { return s.name == "STM32G030C6Tx"; });
    REQUIRE(found != folder.end());
    CHECK(found->pins.size() == 2);
    CHECK(found->footprint == "LQFP-48_7x7mm_P0.5mm");
}

TEST_CASE("Offers are read from the answers of Farnell, TME and DigiKey") {
    using namespace ctrlboard;
    // element14 product search by maker's number (JSON), prices in the currency of the store.
    const std::string farnell = R"({"manufacturerPartNumberSearchReturn":{"numberOfResults":1,"products":[{
        "sku":"9330364","displayName":"RES 10K 0603","translatedManufacturerPartNumber":"MCWR06X1002FTL",
        "productURL":"https://sk.farnell.com/9330364","translatedMinimumOrderQuality":10,"packSize":1,
        "prices":[{"to":99,"from":10,"cost":0.0123},{"to":499,"from":100,"cost":"0,0062"},{"to":1000000,"from":500,"cost":0.0041}],
        "stock":{"level":125000}}]}})";
    const auto fromFarnell = io::offersFromFarnell(farnell, "2026-12-15", "EUR");
    REQUIRE(fromFarnell.size() == 1);
    CHECK(fromFarnell[0].supplier == "Farnell");
    CHECK(fromFarnell[0].mpn == "MCWR06X1002FTL");
    CHECK(fromFarnell[0].sku == "9330364");
    CHECK(fromFarnell[0].minimum == 10);
    CHECK(fromFarnell[0].stock == 125000);
    REQUIRE(fromFarnell[0].breaks.size() == 3);
    CHECK(fromFarnell[0].breaks[1].quantity == 100);
    CHECK(fromFarnell[0].breaks[1].unitPrice == Catch::Approx(0.0062));
    CHECK(fromFarnell[0].currency == "EUR");

    // TME products/data with the scopes prices and stock.
    const std::string tme = R"({"status":"OK","data":{"elements":[{"symbol":"RC0603FR-0710KL","stock_quantity":250000,
        "unit":{"id":"pcs","short_name":"pcs"},
        "prices":{"elements":[{"amount":100,"price":0.0071,"special":false},{"amount":1000,"price":0.0031,"special":false},{"amount":5000,"price":0.0024,"special":false}],
                  "tax":{"type":"VAT","rate":23},"currency":"EUR","type":"NET"}}]}})";
    const auto fromTme = io::offersFromTme(tme, "2026-12-15");
    REQUIRE(fromTme.size() == 1);
    CHECK(fromTme[0].supplier == "TME");
    CHECK(fromTme[0].sku == "RC0603FR-0710KL");
    CHECK(fromTme[0].minimum == 100);
    CHECK(fromTme[0].stock == 250000);
    CHECK(fromTme[0].currency == "EUR");
    CHECK(fromTme[0].breaks.back().unitPrice == Catch::Approx(0.0024));

    // DigiKey ProductDetails v4: one offer for cut tape and one for the reel, which is sold in whole reels.
    const std::string digikey = R"J({"Product":{"ManufacturerProductNumber":"RC0603FR-0710KL","QuantityAvailable":7557063,
        "ProductUrl":"https://www.digikey.sk/en/products/detail/yageo/RC0603FR-0710KL/726880",
        "ProductVariations":[
          {"DigiKeyProductNumber":"311-10.0KHRCT-ND","PackageType":{"Id":2,"Name":"Cut Tape (CT) & Digi-Reel®"},
           "StandardPricing":[{"BreakQuantity":1,"UnitPrice":0.1,"TotalPrice":0.1},{"BreakQuantity":10,"UnitPrice":0.021,"TotalPrice":0.21}],
           "QuantityAvailableforPackageType":4215,"MinimumOrderQuantity":1},
          {"DigiKeyProductNumber":"311-10.0KHRTR-ND","PackageType":{"Id":1,"Name":"Tape & Reel (TR)"},
           "StandardPricing":[{"BreakQuantity":5000,"UnitPrice":0.00384,"TotalPrice":19.2}],
           "QuantityAvailableforPackageType":100000,"MinimumOrderQuantity":5000}]},
        "SearchLocaleUsed":{"Site":"SK","Language":"en","Currency":"EUR"}})J";
    const auto fromDigikey = io::offersFromDigikey(digikey, "2026-12-15", "USD");
    REQUIRE(fromDigikey.size() == 2);
    CHECK(fromDigikey[0].sku == "311-10.0KHRCT-ND");
    CHECK(fromDigikey[0].currency == "EUR");
    CHECK(fromDigikey[0].stock == 4215);
    CHECK(fromDigikey[0].multiple == 1);
    CHECK(fromDigikey[1].minimum == 5000);
    CHECK(fromDigikey[1].multiple == 5000);
    CHECK(fromDigikey[1].mpn == "RC0603FR-0710KL");
    // Nothing from answers that are errors or not JSON at all.
    CHECK(io::offersFromFarnell(R"({"Fault":{"Code":"403"}})", "", "EUR").empty());
    CHECK(io::offersFromTme("<html>", "").empty());
    CHECK(io::offersFromDigikey(R"({"ErrorMessage":"Unauthorized"})", "", "EUR").empty());
}

TEST_CASE("EAGLE's areas kept free of copper and of parts, and milled openings, come over") {
    const std::string brd = R"(<?xml version="1.0" encoding="utf-8"?>
<eagle version="9.6.2"><drawing><board>
<plain>
<wire x1="0" y1="0" x2="40" y2="0" width="0" layer="20"/>
<wire x1="40" y1="0" x2="40" y2="30" width="0" layer="20"/>
<wire x1="40" y1="30" x2="0" y2="30" width="0" layer="20"/>
<wire x1="0" y1="30" x2="0" y2="0" width="0" layer="20"/>
<wire x1="30" y1="20" x2="34" y2="20" width="0" layer="46"/>
<wire x1="34" y1="20" x2="34" y2="24" width="0" layer="46"/>
<wire x1="34" y1="24" x2="30" y2="24" width="0" layer="46"/>
<wire x1="30" y1="24" x2="30" y2="20" width="0" layer="46"/>
<rectangle x1="2" y1="2" x2="8" y2="6" layer="41"/>
<polygon width="0" layer="42"><vertex x="10" y="2"/><vertex x="16" y="2"/><vertex x="13" y="8"/></polygon>
<circle x="20" y="15" radius="2" width="0" layer="39"/>
<rectangle x1="2" y1="20" x2="4" y2="22" layer="43"/>
</plain>
<libraries><library name="lib"><packages>
<package name="ANT"><smd name="1" x="0" y="0" dx="1" dy="1" layer="1"/><rectangle x1="1" y1="-2" x2="5" y2="2" layer="41"/></package>
</packages></library></libraries>
<elements>
<element name="A1" library="lib" package="ANT" value="" x="20" y="25"/>
<element name="A2" library="lib" package="ANT" value="" x="10" y="25" rot="MR0"/>
</elements>
<signals><signal name="RF"><contactref element="A1" pad="1"/></signal></signals>
</board></drawing></eagle>)";
    Board board;
    io::KicadProjectReport report;
    io::importEagleBoard(brd, board, &report);
    REQUIRE(board.outline.size() == 4);
    CHECK(board.cutouts.size() == 1);   // the milled square
    REQUIRE(board.keepouts.size() == 5);
    const int last = board.copperLayers - 1;
    // tRestrict on the front copper, bRestrict on the back, tKeepout for parts on the front side.
    CHECK(board.keepouts[0].layer == 0);
    CHECK(board.keepouts[0].copper);
    CHECK(board.keepouts[0].outline.size() == 4);
    CHECK(board.keepouts[1].layer == last);
    CHECK(board.keepouts[1].outline.size() == 3);
    CHECK_FALSE(board.keepouts[2].copper);
    CHECK(board.keepouts[2].parts);
    // In the packages: where the part stands, and on the other side for the mirrored one.
    int front = 0, back = 0;
    for (std::size_t k = 3; k < board.keepouts.size(); ++k) (board.keepouts[k].layer == 0 ? front : back) += 1;
    CHECK(front == 1);
    CHECK(back == 1);
    CHECK(std::any_of(report.notes.begin(), report.notes.end(), [](const std::string& note) { return note.find("vRestrict") != std::string::npos; }));
}

TEST_CASE("An EAGLE board brings its design rules, its outline past a loose stub, and package keep-outs as courtyards", "[io]") {
    // RTK Surveyor: a short line drawn on past a corner of the outline lost the whole outline. Metro M4: the
    // tKeepout of every package became an area of the board where the part itself might not stand.
    const std::string brd = R"(<?xml version="1.0" encoding="utf-8"?>
<eagle version="9.6.2"><drawing><board>
<plain>
<wire x1="0" y1="0" x2="40" y2="0" width="0" layer="20"/>
<wire x1="40" y1="0" x2="40" y2="30" width="0" layer="20"/>
<wire x1="40" y1="30" x2="0" y2="30" width="0" layer="20"/>
<wire x1="0" y1="30" x2="0" y2="0" width="0" layer="20"/>
<wire x1="40" y1="30" x2="40" y2="30.2" width="0" layer="20"/>
<wire x1="5" y1="5" x2="10" y2="5" width="0" layer="20"/>
<wire x1="10" y1="5" x2="10" y2="10" width="0" layer="20"/>
<wire x1="10" y1="10" x2="5" y2="10" width="0" layer="20"/>
<wire x1="5" y1="10" x2="5" y2="5" width="0" layer="20"/>
</plain>
<libraries><library name="lib"><packages>
<package name="R0603"><smd name="1" x="-0.8" y="0" dx="0.9" dy="1" layer="1"/><smd name="2" x="0.8" y="0" dx="0.9" dy="1" layer="1"/>
<rectangle x1="-1.5" y1="-0.8" x2="1.5" y2="0.8" layer="39"/></package>
</packages></library></libraries>
<designrules name="default">
<param name="mdWireWire" value="6mil"/><param name="mdWirePad" value="7mil"/><param name="mdPadPad" value="8mil"/>
<param name="mdCopperDimension" value="10mil"/><param name="mdDrill" value="9mil"/>
<param name="msWidth" value="5mil"/><param name="msDrill" value="0.3mm"/><param name="rlMinViaOuter" value="4mil"/>
</designrules>
<elements><element name="R1" library="lib" package="R0603" value="1k" x="20" y="20"/></elements>
<signals><signal name="A"><contactref element="R1" pad="1"/></signal></signals>
</board></drawing></eagle>)";
    Board board;
    io::KicadProjectReport report;
    io::importEagleBoard(brd, board, &report);
    REQUIRE(board.outline.size() == 4);   // the stub at the top right corner taken off, the ring kept
    CHECK(board.cutouts.size() == 1);
    CHECK(board.keepouts.empty());        // the keep-out of the package is no area of the board
    REQUIRE(board.footprints.size() == 1);
    CHECK(std::any_of(board.footprints[0].graphics.begin(), board.footprints[0].graphics.end(),
                      [](const FootprintGraphic& g) { return g.layer == DrawLayer::Courtyard; }));
    CHECK(board.rules.clearance == fromMm(6 * 0.0254));   // the least of EAGLE's clearances
    CHECK(board.rules.edgeClearance == fromMm(10 * 0.0254));
    CHECK(board.rules.holeToHole == fromMm(9 * 0.0254));
    CHECK(board.rules.minTrackWidth == fromMm(5 * 0.0254));
    CHECK(board.rules.minViaDrill == fromMm(0.3));
    CHECK(board.rules.minAnnularRing == fromMm(4 * 0.0254));
    CHECK(board.rules.minViaDiameter == fromMm(0.3 + 8 * 0.0254));
}

TEST_CASE("Osifont letters with sharp corners carry no spurs on their tips") {
    // Taking the middle lines of osifont's outlines leaves short spurs at sharp corners (two hooks on top
    // of an M); they are gone, and each of these letters is drawn in its few strokes.
    const std::map<std::string, std::size_t> strokes = {{"M", 3}, {"N", 3}, {"W", 3}, {"V", 2}, {"A", 5}};
    for (const auto& [letter, count] : strokes) {
        INFO(letter);
        REQUIRE(ctrlboard::core::emText(letter, ctrlboard::core::StrokeFace::Osifont).runs.size() <= count);
    }
}

TEST_CASE("The grid origin is kept in the file and comes from KiCad's setup") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.gridOrigin = {fromMm(1.27), fromMm(0.635)};
    REQUIRE(io::readBoard(io::writeBoard(board)).gridOrigin == board.gridOrigin);
    REQUIRE(io::writeBoard(Board{}).find("grid_origin") == std::string::npos);  // none written while it is the corner

    // KiCad: the board's corner is (100, 80), the grid origin 5 mm right and 3 mm up of it (Y grows down there).
    const std::string text = R"((kicad_pcb (version 20240108)
      (setup (grid_origin 105 77))
      (net 0 "")
      (gr_rect (start 100 60) (end 130 80) (layer "Edge.Cuts") (stroke (width 0.1) (type default)))))";
    Board imported;
    io::KicadProjectReport report;
    io::importKicadBoard(text, imported, &report);
    REQUIRE(imported.gridOrigin == Point{fromMm(5), fromMm(3)});
}

TEST_CASE("Numbers and places of foreign files are checked in one way", "[checked]") {
    CHECK(checkedNumber("12.5mil") == 12.5);
    CHECK(checkedNumber("", 7) == 7);
    CHECK(checkedNumber("Info", 7) == 7);   // words, not infinity
    CHECK(checkedNumber("nano", 7) == 7);
    for (const char* wrong : {"nan", "inf", "-inf", "infinity", "1e999", "-1e999"}) {
        CAPTURE(wrong);
        CHECK_THROWS(checkedNumber(wrong));
        CHECK_THROWS(checkedWholeNumber(wrong));
    }
    CHECK(checkedWholeNumber(" -2.54 ") == -2.54);
    CHECK(checkedWholeNumber("", 3) == 3);
    CHECK(checkedWholeNumber("  ", 3) == 3);
    CHECK_THROWS(checkedWholeNumber("12,5"));
    CHECK_THROWS(checkedWholeNumber("12.5mil"));
    CHECK_THROWS(checkedWholeNumber("x"));
    CHECK(checkedCoord(1.4) == 1);
    CHECK(checkedCoord(-1e11) == -100'000'000'000);
    CHECK_THROWS(checkedCoord(1.0001e11));
    CHECK_THROWS(checkedCoord(std::nan("")));
    CHECK_THROWS(checkedCoord(HUGE_VAL));
}

TEST_CASE("A board with what cannot be is refused as a whole", "[checked]") {
    Board good;
    good.setRectangularOutline(fromMm(10), fromMm(10));
    good.addNet("A");
    good.tracks.push_back({1, 0, {0, 0}, {5, 5}, fromMm(0.2)});
    good.vias.push_back({1, {5, 5}, fromMm(0.6), fromMm(0.3)});
    CHECK_NOTHROW(checkBoard(good));
    const auto refused = [&](auto change) {
        Board bad = good;
        change(bad);
        CHECK_THROWS(checkBoard(bad));
    };
    refused([](Board& b) { b.tracks[0].net = 2; });
    refused([](Board& b) { b.tracks[0].net = -1; });
    refused([](Board& b) { b.tracks[0].layer = 2; });
    refused([](Board& b) { b.tracks[0].b.x = kFurthest + 1; });
    refused([](Board& b) { b.vias[0].position.y = -kFurthest - 1; });
    refused([](Board& b) { b.vias[0].to = 5; });
    refused([](Board& b) { b.outline[2].x = std::numeric_limits<Coord>::max(); });
    refused([](Board& b) { b.copperLayers = 0; });
    refused([](Board& b) { b.footprints.emplace_back().rotation = std::nan(""); });
    refused([](Board& b) { b.footprints.emplace_back().pads.emplace_back().net = 9; });
    refused([](Board& b) { b.zones.emplace_back().layer = 7; });
    refused([](Board& b) { b.keepouts.emplace_back().layer = -2; });
    refused([](Board& b) { b.schematic.wires.push_back({{0, 0}, {kFurthest + 1, 0}}); });
    refused([](Board& b) { b.schematic.boxes.emplace_back(); });   // a sheet without its drawing
    // The program's own file says its nets and layers by name: what is none is refused there.
    CHECK_NOTHROW(io::readBoard(io::writeBoard(good)));
}

TEST_CASE("An import that fails leaves the board as it was", "[checked]") {
    Board board;
    board.setRectangularOutline(fromMm(10), fromMm(10));
    board.addNet("MINE");
    const std::string before = io::writeBoard(board);
    io::KicadProjectReport report;
    report.notes = {"mine"};
    // Good for a while, then a number that is none: a track had been read by then.
    CHECK_THROWS(io::importKicadBoard(R"((kicad_pcb (version 20240108) (net 0 "") (net 1 "A")
        (segment (start 0 0) (end 5 0) (width 0.2) (layer "F.Cu") (net 1))
        (segment (start 0 0) (end inf 0) (width 0.2) (layer "F.Cu") (net 1))))", board, &report));
    CHECK_THROWS(io::importKicadBoard(R"((kicad_pcb (version 20240108) (net 0 "") (net 1 "A") (segment (start 0 0) (end 1e12 0) (width 0.2) (layer "F.Cu") (net 1))))", board, &report));
    const std::string head = R"(<?xml version="1.0"?><eagle><drawing><board><signals><signal name="A">)", tail = "</signal></signals></board></drawing></eagle>";
    CHECK_THROWS(io::importEagleBoard(head + R"(<wire x1="0" y1="0" x2="5" y2="0" width="0.2" layer="1"/><wire x1="nan" y1="0" x2="5" y2="0" width="0.2" layer="1"/>)" + tail, board, &report));
    CHECK_THROWS(io::importEagleBoard(head + R"(<wire x1="1e30" y1="0" x2="5" y2="0" width="0.2" layer="1"/>)" + tail, board, &report));
    CHECK_THROWS(io::importEagleBoard(head + R"(<wire x1="1,5" y1="0" x2="5" y2="0" width="0.2" layer="1"/>)" + tail, board, &report));
    CHECK(io::writeBoard(board) == before);
    CHECK(report.notes == std::vector<std::string>{"mine"});
    CHECK(report.tracks == 0);
    // The same without the fault goes in.
    io::importEagleBoard(head + R"(<wire x1="0" y1="0" x2="5" y2="0" width="0.2" layer="1"/>)" + tail, board, &report);
    CHECK(board.tracks.size() == 1);
}

TEST_CASE("An EAGLE file whose elements do not close in order is refused", "[checked]") {
    using Catch::Matchers::ContainsSubstring;
    const auto read = [](const std::string& text) {
        Board board;
        io::importEagleBoard("<?xml version=\"1.0\"?>" + text, board);
    };
    CHECK_NOTHROW(read("<!DOCTYPE eagle SYSTEM \"eagle.dtd\"><!-- a > b --><eagle><drawing><board><plain/><signals></signals ></board></drawing></eagle>\n"));
    CHECK_THROWS_WITH(read("<eagle><drawing><board></drawing></board></eagle>"), ContainsSubstring("<board> is closed by </drawing>"));
    CHECK_THROWS_WITH(read("<eagle><drawing></drawing></eagle></eagle>"), ContainsSubstring("closes nothing"));
    CHECK_THROWS_WITH(read("<eagle><drawing><board>"), ContainsSubstring("ends within <board>"));
    CHECK_THROWS_WITH(read("<eagle>< x=\"1\"/></eagle>"), ContainsSubstring("no name"));
}

TEST_CASE("A damaged model file is refused before anything is taken from it", "[checked]") {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / ("ctrlboard_models_" + std::to_string(std::random_device{}()) + ".ctrlmodels");
    Mesh3 mesh;
    mesh.vertices = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1};
    mesh.colours = {0xff0000, 0x00ff00};
    io::writeModelFile(path.string(), {{"part", finishMesh(mesh)}});
    const std::string good = io::readTextFile(path.string());
    CHECK(io::ModelFile(path.string()).load("part")->triangles() == 2);
    const auto with = [&](std::size_t at, const std::string& bytes) {
        std::string bad = good;
        bad.replace(at, bytes.size(), bytes);
        io::writeTextFile(path.string(), bad);
    };
    // Magic 8, count 4; name size 2, name 4, offset 8, size 4; then triangles 4, corners 4, low 12, high 12 ...
    with(8, "\xff\xff\xff\xff");
    CHECK_THROWS(io::ModelFile(path.string()));
    with(12, "\xff\xff");
    CHECK_THROWS(io::ModelFile(path.string()));
    with(18, std::string(7, '\xff'));                    // the model lies past the end
    CHECK_THROWS(io::ModelFile(path.string()));
    with(18, std::string(8, '\0'));                      // in the list
    CHECK_THROWS(io::ModelFile(path.string()));
    with(26, "\xff\xff\xff\x7f");                       // longer than the file
    CHECK_THROWS(io::ModelFile(path.string()));
    const std::string nan("\0\0\xc0\x7f", 4), infinite("\0\0\x80\x7f", 4), huge("\0\0\0\x7e", 4);
    for (const std::string& value : {nan, infinite, huge}) {
        for (const std::size_t at : {38u, 50u}) {
            with(at, value);
            CHECK(io::ModelFile(path.string()).load("part") == nullptr);
        }
    }
    with(34, "\xff\xff\xff\x7f");                       // corners there cannot be
    CHECK(io::ModelFile(path.string()).load("part") == nullptr);
    std::filesystem::remove(path);
}

TEST_CASE("Models set aside one at a time make the same file", "[io]") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("ctrlboard_aside_" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(folder);
    const auto part = [](float size) {
        Mesh3 mesh;
        mesh.vertices = {0, 0, 0, size, 0, 0, 0, size, 0};
        mesh.colours = {0x102030};
        mesh.source = "part.step";
        return finishMesh(mesh);
    };
    const auto small = part(1), large = part(5);
    const std::string whole = (folder / "whole.ctrlmodels").string(), piece = (folder / "piece.ctrlmodels").string();
    io::writeModelFile(whole, {{"a", large}, {"b", small}});
    {
        io::ModelFileWriter writer(piece);
        const auto first = writer.add(*small), unused = writer.add(*part(9)), second = writer.add(*large);
        CHECK(first->triangles() == 0);
        CHECK(first->source == "part.step");
        CHECK(second->max[0] == 5.0f);
        writer.write({{"a", second}, {"b", first}});
    }
    CHECK(io::readTextFile(piece) == io::readTextFile(whole));
    CHECK(io::ModelFile(piece).load("a")->max[0] == 5.0f);
    CHECK_FALSE(std::filesystem::exists(piece + ".part"));
    std::filesystem::remove_all(folder);
}

TEST_CASE("Models with corners that are none do not get in", "[checked]") {
    // As text, and as binary.
    const auto stl = [](const std::string& x) { return "solid a\nfacet normal 0 0 1\nouter loop\nvertex " + x + " 0 0\nvertex 1 0 0\nvertex 0 1 0\nendloop\nendfacet\nendsolid a\n"; };
    CHECK(io::readStl(stl("0"), 1).size() == 9);
    for (const char* wrong : {"nan", "inf", "1e30", "abc", "1,5"}) {
        CAPTURE(wrong);
        CHECK_THROWS(io::readStl(stl(wrong), 1));
    }
    std::string binary(84, '\0');
    binary[80] = 1;
    binary += std::string(50, '\0');
    CHECK(io::readStl(binary, 1).size() == 9);
    binary.replace(84 + 12, 4, std::string("\0\0\xc0\x7f", 4));
    CHECK_THROWS(io::readStl(binary, 1));
    // Triangles without a surface are left out, with their colours.
    Mesh3 mesh;
    mesh.vertices = {0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, std::nanf(""), 0, 0, 0, 1, 0};
    mesh.colours = {1, 2, 3};
    const auto done = finishMesh(mesh);
    REQUIRE(done->triangles() == 1);
    CHECK(done->colours == std::vector<std::uint32_t>{2});
    CHECK(done->max[0] == 1);
}

TEST_CASE("A packed file says how large it is and may not be larger", "[checked]") {
    const std::string zeros(5'000'000, '\0');
    // A stored block and a block of repeats, by hand: "a", then 258 of it 200 times.
    CHECK(io::readZipArchive(io::zipArchive({{"a", "text"}, {"b", zeros}})).at("b").size() == zeros.size());
    const std::string packed("\x4b\x04\x00", 3);   // "a" with the fixed codes
    CHECK(io::inflateRaw(packed) == "a");
    CHECK_THROWS(io::inflateRaw(packed, 0));
    // A directory of many entries that all name the same bytes, each a third of what may be unpacked.
    std::string archive = io::zipArchive({{"a", "text"}});
    const std::size_t entry = archive.rfind("PK\x01\x02"), end = archive.rfind("PK\x05\x06");
    std::string one = archive.substr(entry, end - entry);
    one.replace(24, 4, std::string("\0\0\0\x20", 4));   // half a GB, it says
    std::string tail = archive.substr(end);
    tail[10] = 5;
    CHECK_THROWS(io::readZipArchive(archive.substr(0, entry) + one + one + one + one + one + tail));
}

TEST_CASE("Teardrops of a KiCad board are laid anew, not taken as pours") {
    const std::string text = R"PCB((kicad_pcb (version 20221018) (generator pcbnew) (general (thickness 1.6))
  (layers (0 "F.Cu" signal) (31 "B.Cu" signal) (44 "Edge.Cuts" user))
  (net 0 "") (net 1 "A")
  (gr_rect (start 100 100) (end 130 120) (stroke (width 0.1) (type default)) (fill none) (layer "Edge.Cuts"))
  (via (at 105 110) (size 1.2) (drill 0.5) (layers "F.Cu" "B.Cu") (net 1))
  (via (at 125 110) (size 1.2) (drill 0.5) (layers "F.Cu" "B.Cu") (net 1))
  (segment (start 105 110) (end 125 110) (width 0.25) (layer "F.Cu") (net 1))
  (zone (net 1) (net_name "A") (layer "F.Cu") (name "$teardrop_padvia$") (hatch edge 0.5) (priority 30000)
    (attr (teardrop (type padvia))) (connect_pads yes (clearance 0)) (min_thickness 0.0254) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))
    (polygon (pts (xy 106.5 109.9) (xy 105 109.4) (xy 105 110.6) (xy 106.5 110.1))))
))PCB";
    Board board;
    io::importKicadBoard(text, board, nullptr);
    CHECK(board.zones.empty());
    CHECK(board.teardrops);
    CHECK(std::count_if(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return !t.teardrop; }) == 1);
    CHECK(std::any_of(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.teardrop; }));
}

TEST_CASE("Gold fingers drawn on copper and mask in one, and areas on the maker's own layers", "[io][layers]") {
    Board board;
    io::importKicadBoard(R"((kicad_pcb (version 20241229) (net 0 "")
      (gr_rect (start 0 0) (end 40 20) (layer "Edge.Cuts"))
      (gr_rect (start 5 1) (end 7 6) (stroke (width 0.05) (type default)) (fill yes) (layers "F.Cu" "F.Mask"))
      (gr_poly (pts (xy 0 0) (xy 40 0) (xy 40 20)) (stroke (width 0.05) (type solid)) (fill yes) (layer "User.4"))
      (gr_poly (pts (xy 1 1) (xy 4 1) (xy 4 2)) (stroke (width 0.05) (type solid)) (fill yes) (layer "F.SilkS"))))", board);
    REQUIRE(board.zones.size() == 1);
    CHECK(board.zones[0].solid);
    CHECK(board.zones[0].layer == 0);
    REQUIRE(board.drawings.size() == 3);
    const auto on = [&](DrawLayer layer) { return *std::find_if(board.drawings.begin(), board.drawings.end(), [&](const FootprintGraphic& g) { return g.layer == layer; }); };
    CHECK(on(DrawLayer::Mask).filled);
    CHECK(on(DrawLayer::Mask).points[0] == Point{fromMm(5), fromMm(19)});
    CHECK_FALSE(on(DrawLayer::Drawings).filled);
    CHECK(on(DrawLayer::Silkscreen).filled);
}

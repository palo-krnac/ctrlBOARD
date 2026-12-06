#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <string>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/KicadImport.h"
#include "ctrlboard/io/Outputs.h"
#include "helpers.h"

using namespace ctrlboard::core;
using namespace ctrlboard;

namespace {

Point at(double x, double y) { return {fromMm(x), fromMm(y)}; }

SchSymbol part(const std::string& symbolName, const std::string& reference, double x, double y, int rotation = 0) {
    SchSymbol symbol;
    symbol.symbol = builtinSymbols().at(symbolName);
    symbol.reference = reference;
    symbol.footprint = "R_0603";
    symbol.position = at(x, y);
    symbol.rotation = rotation;
    if (symbol.symbol.power) {
        symbol.value = symbolName == "GND" ? "GND" : "+5V";
    }
    return symbol;
}

std::map<std::string, std::vector<std::string>> netsOf(const Schematic& schematic) {
    std::map<std::string, std::vector<std::string>> nets;
    for (const SchNet& net : findSchematicNets(schematic).nets) {
        for (const auto& [reference, pin] : net.pins) {
            nets[net.name].push_back(reference + "." + pin);
        }
    }
    return nets;
}

int count(const SchConnectivity& connectivity, const std::string& type) {
    return static_cast<int>(std::count_if(connectivity.problems.begin(), connectivity.problems.end(),
                                          [&](const SchProblem& problem) { return problem.type == type; }));
}

}  // namespace

TEST_CASE("Pins follow the position, rotation and mirroring of their symbol") {
    // A resistor stands upright: pin 1 on top at (0, 3.81), pin 2 below.
    SchSymbol r = part("R", "R1", 10.16, 20.32);
    REQUIRE(pinPosition(r, r.symbol.pins[0]) == at(10.16, 24.13));
    REQUIRE(pinPosition(r, r.symbol.pins[1]) == at(10.16, 16.51));
    r.rotation = 90;  // counter-clockwise: the top pin goes to the left
    REQUIRE(pinPosition(r, r.symbol.pins[0]) == at(6.35, 20.32));
    r.rotation = 270;
    REQUIRE(pinPosition(r, r.symbol.pins[0]) == at(13.97, 20.32));

    SchSymbol box;
    box.symbol = makeBoxSymbol("IC", "U", {{"1", "A", "left"}, {"2", "B", "right"}});
    const Point left = pinPosition(box, box.symbol.pins[0]);
    box.mirror = true;
    REQUIRE(pinPosition(box, box.symbol.pins[0]) == Point{-left.x, left.y});
}

TEST_CASE("A box symbol puts its pins on the grid, on the sides they ask for") {
    const SymbolDef symbol = makeBoxSymbol("MCU", "U", {{"1", "VCC", "top"}, {"2", "GND", "bottom"}, {"3", "IO1", "left"},
                                                        {"4", "IO2", "left"}, {"5", "IO3", "left"}, {"6", "TX", "right"},
                                                        {"7", "LONG_PIN_NAME_HERE", "right"}});
    REQUIRE(symbol.pins.size() == 7);
    std::map<std::string, SymbolPin> pins;
    for (const SymbolPin& pin : symbol.pins) {
        REQUIRE(pin.at.x % kSchematicGrid == 0);
        REQUIRE(pin.at.y % kSchematicGrid == 0);
        pins[pin.number] = pin;
    }
    REQUIRE(pins["3"].at.x < 0);
    REQUIRE(pins["3"].angle == 0);
    REQUIRE(pins["6"].at.x > 0);
    REQUIRE(pins["6"].angle == 180);
    REQUIRE(pins["1"].at.y > 0);
    REQUIRE(pins["2"].at.y < 0);
    // Listed first, drawn on top; one grid step between neighbours.
    REQUIRE(pins["3"].at.y - pins["4"].at.y == kSchematicGrid);
    REQUIRE(pins["4"].at.y - pins["5"].at.y == kSchematicGrid);
    // The pins are outside the body rectangle.
    const SymbolGraphic& body = symbol.graphics.front();
    REQUIRE(pins["3"].at.x < body.a.x);
    REQUIRE(pins["6"].at.x > body.b.x);
}

TEST_CASE("Wires join pins; a wire end on a wire is a junction, a crossing is not") {
    Schematic schematic;
    // R1 above R2, joined by a wire; R3 hangs on the middle of that wire.
    schematic.symbols = {part("R", "R1", 0, 20.32), part("R", "R2", 0, 0), part("R", "R3", 10.16, 10.16, 90)};
    schematic.wires.push_back({at(0, 16.51), at(0, 3.81)});       // R1.2 to R2.1
    schematic.wires.push_back({at(0, 10.16), at(6.35, 10.16)});   // from the middle of it to R3.1
    auto nets = netsOf(schematic);
    REQUIRE(nets.size() == 1);
    REQUIRE(nets.at("Net-(R1-2)") == std::vector<std::string>{"R1.2", "R2.1", "R3.1"});

    // A wire that crosses the first one without ending on it joins nothing to it.
    schematic.symbols.push_back(part("R", "R4", -10.16, 7.62, 90));
    schematic.symbols.push_back(part("R", "R5", 20.32, 7.62, 90));
    schematic.wires.push_back({at(-6.35, 7.62), at(16.51, 7.62)});  // R4.2 to R5.1, across the vertical wire
    nets = netsOf(schematic);
    REQUIRE(nets.size() == 2);
    REQUIRE(nets.at("Net-(R4-2)") == std::vector<std::string>{"R4.2", "R5.1"});
    REQUIRE(nets.at("Net-(R1-2)").size() == 3);
}

TEST_CASE("Labels and power symbols name nets and join what is far apart") {
    Schematic schematic;
    schematic.symbols = {part("R", "R1", 0, 0), part("R", "R2", 50.8, 0), part("C", "C1", 101.6, 0),
                         part("GND", "#PWR1", 0, -3.81), part("GND", "#PWR2", 101.6, -3.81), part("PWR", "#PWR3", 0, 3.81)};
    schematic.labels = {{"SDA", at(50.8, 3.81)}, {"SDA", at(101.6, 3.81)}};
    const auto nets = netsOf(schematic);
    REQUIRE(nets.at("GND") == std::vector<std::string>{"C1.2", "R1.2"});
    REQUIRE(nets.at("SDA") == std::vector<std::string>{"C1.1", "R2.1"});
    REQUIRE(nets.at("+5V") == std::vector<std::string>{"R1.1"});
    // R2 pin 2 is joined to nothing.
    const SchConnectivity connectivity = findSchematicNets(schematic);
    REQUIRE(count(connectivity, "unconnected_pin") == 1);
    REQUIRE(connectivity.problems[0].message == "pin R2.2 is not connected");
}

TEST_CASE("The schematic check finds what is wrong") {
    Schematic schematic;
    schematic.symbols = {part("R", "R1", 0, 0), part("R", "R1", 20.32, 0), part("R", "R3", 40.64, 0)};
    schematic.symbols[2].footprint.clear();
    schematic.wires.push_back({at(0, 3.81), at(0, 12.7)});            // from R1.1 up to nothing
    schematic.labels = {{"A", at(20.32, 3.81)}, {"B", at(20.32, 3.81)},  // two names on one pin
                        {"LOST", at(80, 80)}};
    const SchConnectivity connectivity = findSchematicNets(schematic);
    REQUIRE(count(connectivity, "duplicate_reference") == 1);
    REQUIRE(count(connectivity, "no_footprint") == 1);
    REQUIRE(count(connectivity, "dangling_wire") == 1);
    REQUIRE(count(connectivity, "two_names") == 1);
    REQUIRE(count(connectivity, "loose_label") == 1);
    REQUIRE(count(connectivity, "unconnected_pin") == 5);  // all but the pin with the two labels

    // A clean schematic has no findings.
    Schematic clean;
    clean.symbols = {part("R", "R1", 0, 0), part("GND", "#PWR1", 0, -3.81), part("PWR", "#PWR2", 0, 3.81)};
    REQUIRE(findSchematicNets(clean).problems.empty());
}

TEST_CASE("References are numbered per prefix") {
    Schematic schematic;
    REQUIRE(schematic.nextReference("R") == "R1");
    schematic.symbols = {part("R", "R1", 0, 0), part("R", "R7", 0, 0), part("C", "C2", 0, 0)};
    REQUIRE(schematic.nextReference("R") == "R8");
    REQUIRE(schematic.nextReference("C") == "C3");
    REQUIRE(schematic.nextReference("U") == "U1");
    REQUIRE(schematic.findSymbol("R7") == 1);
    REQUIRE(schematic.findSymbol("R9") == -1);
}

TEST_CASE("The schematic is saved with the board, and symbols with the library") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic.symbols = {part("R", "R1", 10.16, 20.32, 90), part("LED", "D1", 30.48, 20.32), part("GND", "#PWR1", 30.48, 12.7)};
    board.schematic.symbols[0].value = "330";
    board.schematic.symbols[0].mirror = true;
    board.schematic.symbols[1].fields["mpn"] = "LTST-C190KRKT";
    board.schematic.wires.push_back({at(13.97, 20.32), at(30.48, 24.13)});
    board.schematic.labels.push_back({"LED_A", at(20.32, 20.32)});

    const std::string text = io::writeBoard(board);
    const Board loaded = io::readBoard(text);
    REQUIRE(io::writeBoard(loaded) == text);
    REQUIRE(loaded.schematic.symbols.size() == 3);
    REQUIRE(loaded.schematic.symbols[0].mirror);
    REQUIRE(loaded.schematic.symbols[1].symbol.pins[0].name == "K");
    REQUIRE(loaded.schematic.symbols[1].symbol.graphics.size() == board.schematic.symbols[1].symbol.graphics.size());
    REQUIRE(loaded.schematic.symbols[2].symbol.power);

    // A board without a schematic has no schematic section in its file.
    Board plain;
    REQUIRE(io::writeBoard(plain).find("schematic") == std::string::npos);

    const SymbolDef box = makeBoxSymbol("IC", "U", {{"1", "A", "left"}, {"2", "B", "right"}});
    const std::string library = io::writeLibrary({test::chip("", 0, 0)}, {box, builtinSymbols().at("C")});
    REQUIRE(io::readLibrary(library).size() == 1);
    const std::vector<SymbolDef> symbols = io::readLibrarySymbols(library);
    REQUIRE(symbols.size() == 2);
    REQUIRE(symbols[0].pins[1].name == "B");
    REQUIRE(symbols[0].pins[1].at == box.pins[1].at);
}

TEST_CASE("KiCad symbols are imported with their pins and drawing") {
    const std::string kicad = R"((kicad_symbol_lib (version 20231120) (generator "test")
      (symbol "Regulator" (pin_names (offset 0.254)) (exclude_from_sim no) (in_bom yes) (on_board yes)
        (property "Reference" "U" (at -3.81 3.175 0) (effects (font (size 1.27 1.27))))
        (property "Value" "Regulator" (at 0 3.175 0))
        (property "Footprint" "Package_TO_SOT_SMD:SOT-23" (at 0 5.715 0))
        (symbol "Regulator_0_1"
          (rectangle (start -5.08 1.905) (end 5.08 -5.08) (stroke (width 0.254) (type default)) (fill (type background)))
          (polyline (pts (xy -1 -1) (xy 0 -2) (xy 1 -1)) (stroke (width 0)) (fill (type none)))
          (circle (center 0 0) (radius 0.5) (stroke (width 0)) (fill (type none))))
        (symbol "Regulator_1_1"
          (pin power_in line (at -7.62 0 0) (length 2.54) (name "VI" (effects (font (size 1.27 1.27)))) (number "3" (effects (font (size 1.27 1.27)))))
          (pin power_in line (at 0 -7.62 90) (length 2.54) (name "GND") (number "1"))
          (pin power_out line (at 7.62 0 180) (length 2.54) (name "~") (number "2"))))
      (symbol "Regulator_3V3" (extends "Regulator")
        (property "Reference" "U" (at 0 0 0))
        (property "Footprint" "" (at 0 0 0)))
      (symbol "GND" (power) (pin_names (offset 0))
        (property "Reference" "#PWR" (at 0 -6.35 0))
        (symbol "GND_0_1" (polyline (pts (xy 0 0) (xy 0 -1.27) (xy 1.27 -1.27)) (stroke (width 0)) (fill (type none))))
        (symbol "GND_1_1" (pin power_in line (at 0 0 270) (length 0) (name "GND") (number "1"))))
    ))";
    const std::vector<SymbolDef> symbols = io::importKicadSymbols(kicad);
    REQUIRE(symbols.size() == 3);
    const SymbolDef& regulator = symbols[0];
    REQUIRE(regulator.name == "Regulator");
    REQUIRE(regulator.prefix == "U");
    REQUIRE(regulator.footprint == "SOT-23");
    REQUIRE(regulator.pins.size() == 3);
    REQUIRE(regulator.pins[0].number == "3");
    REQUIRE(regulator.pins[0].name == "VI");
    REQUIRE(regulator.pins[0].at == at(-7.62, 0));
    REQUIRE(regulator.pins[1].angle == 90);
    REQUIRE(regulator.pins[2].name.empty());  // "~" means no name
    REQUIRE(regulator.graphics.size() == 4);  // rectangle, two lines, circle
    REQUIRE(regulator.graphics[0].filled);

    // A derived symbol has the drawing and the pins of its parent.
    REQUIRE(symbols[1].name == "Regulator_3V3");
    REQUIRE(symbols[1].pins.size() == 3);
    REQUIRE(symbols[1].footprint == "SOT-23");
    REQUIRE(symbols[2].power);
    REQUIRE(symbols[2].prefix == "#PWR");

    REQUIRE_THROWS(io::importKicadSymbols("(kicad_pcb)"));
}

TEST_CASE("The schematic becomes parts and nets on the board") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic.symbols = {part("R", "R1", 0, 0), part("R", "R2", 0, -7.62), part("GND", "#PWR1", 0, -11.43),
                               part("PWR", "#PWR2", 0, 3.81)};
    board.schematic.symbols[0].value = "10k";
    board.schematic.symbols[1].doNotPlace = true;

    const io::Netlist netlist = io::schematicNetlist(board.schematic);
    REQUIRE(netlist.components.size() == 2);  // power symbols are not parts
    REQUIRE(netlist.nets.size() == 3);

    const std::map<std::string, Footprint> library = {{"R_0603", test::chip("", 0, 0)}};
    const io::NetlistReport report = io::applyNetlist(board, netlist, library);
    REQUIRE(report.added == std::vector<std::string>{"R1", "R2"});
    REQUIRE(report.missing.empty());
    const Footprint& r1 = board.footprints[board.findFootprint("R1")];
    const Footprint& r2 = board.footprints[board.findFootprint("R2")];
    REQUIRE(r1.value == "10k");
    REQUIRE(r2.doNotPlace);
    REQUIRE(board.nets[r1.pads[0].net].name == "+5V");
    REQUIRE(board.nets[r1.pads[1].net].name == "Net-(R1-2)");
    REQUIRE(r1.pads[1].net == r2.pads[0].net);
    REQUIRE(board.nets[r2.pads[1].net].name == "GND");

    const std::string svg = io::renderSchematicSvg(board.schematic);
    REQUIRE(svg.rfind("<svg", 0) == 0);
    REQUIRE(svg.find(">R1<") != std::string::npos);
    REQUIRE(svg.find(">+5V<") != std::string::npos);
}

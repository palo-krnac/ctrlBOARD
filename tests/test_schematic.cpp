#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "ctrleda/core/BasicLibrary.h"
#include "ctrleda/core/Board.h"
#include "ctrleda/core/Copper.h"
#include "ctrleda/core/SchEdit.h"
#include "ctrleda/core/Schematic.h"
#include "ctrleda/io/BoardFile.h"
#include "ctrleda/io/KicadImport.h"
#include "ctrleda/io/Outputs.h"
#include "ctrleda/io/Simulation.h"
#include "helpers.h"

using namespace ctrleda::core;
using namespace ctrleda;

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

TEST_CASE("Buses, notes and not-connected marks are drawn but carry no signal") {
    Schematic schematic;
    schematic.symbols = {part("R", "R1", 0, 0), part("R", "R2", 20.32, 0)};
    // A bus drawn across both upper pins joins nothing.
    SchWire bus{at(0, 3.81), at(20.32, 3.81)};
    bus.bus = true;
    schematic.wires.push_back(bus);
    schematic.texts.push_back({"Divider", at(5, 20)});
    SchConnectivity connectivity = findSchematicNets(schematic);
    REQUIRE(count(connectivity, "dangling_wire") == 0);
    REQUIRE(count(connectivity, "unconnected_pin") == 4);
    for (const SchNet& net : connectivity.nets) {
        REQUIRE(net.pins.size() <= 1);
    }
    // A pin marked as not connected is no longer reported.
    schematic.noConnects = {at(0, 3.81), at(0, -3.81)};
    connectivity = findSchematicNets(schematic);
    REQUIRE(count(connectivity, "unconnected_pin") == 2);

    // All of it is kept in the file and drawn in the picture.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic = schematic;
    const std::string path = (std::filesystem::temp_directory_path() / "ctrleda-sch-extras.ctrlboard").string();
    io::saveBoard(board, path);
    const Board loaded = io::loadBoard(path);
    REQUIRE(loaded.schematic.wires.size() == 1);
    REQUIRE(loaded.schematic.wires[0].bus);
    REQUIRE(loaded.schematic.texts.size() == 1);
    REQUIRE(loaded.schematic.texts[0].text == "Divider");
    REQUIRE(loaded.schematic.noConnects.size() == 2);
    const std::string svg = io::renderSchematicSvg(loaded.schematic);
    REQUIRE(svg.find(io::drawingStyle().bus) != std::string::npos);
    REQUIRE(svg.find("Divider") != std::string::npos);
}

TEST_CASE("The sheet has a frame with a title block that is filled in") {
    Schematic schematic;
    schematic.symbols = {part("R", "R1", 0, 0)};
    // As it comes: the name of the project is the title.
    std::string svg = io::renderSchematicSvg(schematic, io::drawingStyle(), "divider");
    REQUIRE(svg.find(">divider</title>") != std::string::npos);
    REQUIRE(svg.find(">ctrlEDA</title>") != std::string::npos);

    // The full frame on A4: zones, and every field in its place.
    schematic.frame = builtinFrame("ctrlEDA full");
    schematic.sheet.title = "Voltage divider";
    schematic.sheet.number = "E-0042";
    schematic.sheet.revision = "B";
    schematic.sheet.author = "Palo <K>";
    schematic.sheet.paper = "A4";
    io::centreSheet(schematic);
    const io::SchematicFrame bounds = io::schematicFrame(schematic);
    REQUIRE(bounds.maxX - bounds.minX == 297e6);
    REQUIRE(bounds.maxY - bounds.minY == 210e6);
    REQUIRE(schematic.sheet.origin.x % kSchematicGrid == 0);
    // The part lies on the sheet.
    REQUIRE((bounds.minX < 0 && bounds.maxX > 0 && bounds.minY < 0 && bounds.maxY > 0));
    svg = io::renderSchematicSvg(schematic, io::drawingStyle(), "divider");
    for (const char* written : {">Voltage divider<", ">E-0042<", ">B<", ">Palo &lt;K&gt;<", ">divider<", ">1 / 1<", ">A4<", ">A</title>", ">6</title>"}) {
        INFO(written);
        REQUIRE(svg.find(written) != std::string::npos);
    }
    schematic.sheet.landscape = false;
    REQUIRE(sheetSize(schematic.sheet) == std::pair<double, double>{210, 297});

    // The sheet and a frame of one's own are kept in the file; a frame file is read back as it was.
    FrameTemplate own = schematic.frame;
    own.name = "Mine";
    own.texts.push_back({3, 3, "Checked: ${AUTHOR}", 2, true, false});
    own.lines.push_back({0, 4, 20, 4, 0.3});
    schematic.frame = own;
    REQUIRE(io::readFrame(io::writeFrame(own)) == own);
    REQUIRE_THROWS(io::readFrame("{}"));
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic = schematic;
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.schematic.sheet == schematic.sheet);
    REQUIRE(loaded.schematic.frame == own);
    // A board without a sheet of its own says nothing about it in the file.
    REQUIRE(io::writeBoard(Board{}).find("\"frame\"") == std::string::npos);

    // No frame: a border only.
    schematic.frame = builtinFrame("None");
    REQUIRE(io::renderSchematicSvg(schematic, io::drawingStyle(), "divider").find(">divider<") == std::string::npos);
}

TEST_CASE("The title block has KiCad's fields and papers, and the frame can be clicked") {
    Schematic schematic;
    schematic.symbols = {part("R", "R1", 0, 0)};
    schematic.frame = builtinFrame("Standard");
    REQUIRE(schematic.frame.name == "Standard");
    schematic.sheet.title = "Divider";
    schematic.sheet.revision = "C";
    schematic.sheet.comments[0] = "First note";
    schematic.sheet.comments[3] = "Fourth note";
    schematic.sheet.comments[8] = "Ninth";
    schematic.sheet.paper = "A4";
    io::centreSheet(schematic);
    std::string svg = io::renderSchematicSvg(schematic, io::drawingStyle(), "divider");
    for (const char* written : {">First note<", ">Fourth note<", ">Divider<", ">Rev: C<", ">Size: A4<", ">Sheet: 1/1<"}) {
        INFO(written);
        REQUIRE(svg.find(written) != std::string::npos);
    }
    // KiCad's names of the fields mean the same; ${##} is not read as ${#} with a "#" after it.
    REQUIRE(frameText("${COMMENT9} ${REVISION} ${ISSUE_DATE} ${FILENAME} ${#}/${##}", schematic.sheet, "f", 2, 5) == "Ninth C  f 2/5");

    // The papers of KiCad: the ANSI sizes, its US names, and a paper of one's own size.
    schematic.sheet.paper = "D";
    REQUIRE(sheetSize(schematic.sheet) == std::pair<double, double>{863.6, 558.8});
    REQUIRE(paperFromKicad("USLetter") == "Letter");
    REQUIRE(paperFromKicad("USLedger") == "Tabloid");
    REQUIRE(paperFromKicad("A3") == "A3");
    schematic.sheet.paper = "User";
    REQUIRE(sheetSize(schematic.sheet) == std::pair<double, double>{0, 0});   // no size given yet
    schematic.sheet.userWidth = 200;
    schematic.sheet.userHeight = 400;
    REQUIRE(sheetSize(schematic.sheet) == std::pair<double, double>{400, 200});   // laid wide
    schematic.sheet.landscape = false;
    REQUIRE(sheetSize(schematic.sheet) == std::pair<double, double>{200, 400});
    REQUIRE(frameText("${PAPER}", schematic.sheet, "f") == "200 x 400 mm");

    // All of it is kept in the file.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic = schematic;
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.schematic.sheet == schematic.sheet);
    REQUIRE(loaded.schematic.sheet.comments[8] == "Ninth");
    REQUIRE(loaded.schematic.sheet.userHeight == 400);

    // Where the title block is, and what is the frame: a click there asks for the settings of the sheet.
    schematic.sheet.paper = "A4";
    schematic.sheet.landscape = true;
    io::centreSheet(schematic);
    const io::SchematicFrame sheet = io::schematicFrame(schematic);
    const io::SchematicFrame block = io::titleBlockArea(schematic);
    REQUIRE(block.maxX - block.minX == 110e6);
    REQUIRE(block.maxY - block.minY == 44e6);
    REQUIRE(sheet.maxX - block.maxX == 12e6);   // margin and gap
    REQUIRE(block.minY - sheet.minY == 12e6);
    const auto at = [](double x, double y) { return Point{static_cast<Coord>(x), static_cast<Coord>(y)}; };
    REQUIRE(io::onSheetFrame(schematic, at((block.minX + block.maxX) / 2, (block.minY + block.maxY) / 2)));   // in the title block
    REQUIRE(io::onSheetFrame(schematic, at(sheet.minX + 5e6, (sheet.minY + sheet.maxY) / 2)));               // on the left border
    REQUIRE(!io::onSheetFrame(schematic, at((sheet.minX + sheet.maxX) / 2, (sheet.minY + sheet.maxY) / 2)));   // in the middle of the drawing
    REQUIRE(!io::onSheetFrame(schematic, at(sheet.minX - 5e6, sheet.minY)));                                  // off the paper
    schematic.frame = builtinFrame("None");
    REQUIRE(io::titleBlockArea(schematic).maxX == 0);
}

TEST_CASE("A bus carries its nets by their names, also into a sheet") {
    REQUIRE(busMembers("D[0..3]") == std::vector<std::string>{"D0", "D1", "D2", "D3"});
    REQUIRE(busMembers("A[2..0]_N") == std::vector<std::string>{"A2_N", "A1_N", "A0_N"});
    REQUIRE(busMembers("D3").empty());
    REQUIRE(busMembers("[0..3]").empty());
    // A group bus: the signals named in braces, under the name before them.
    REQUIRE(busMembers("USB{DP DM}") == std::vector<std::string>{"USB.DP", "USB.DM"});
    REQUIRE(busMembers("{CLK D[0..1]}") == std::vector<std::string>{"CLK", "D0", "D1"});
    REQUIRE(busMembers("MEM{A[1..0] WE}") == std::vector<std::string>{"MEM.A1", "MEM.A0", "MEM.WE"});
    REQUIRE(busMembers("USB{}").empty());

    // Top: R1.2 goes into the bus D[0..3] as D1, R2.2 as X9 (no net of the bus), R3.2 with no name at all.
    Schematic top;
    top.symbols = {part("R", "R1", 0, 0), part("R", "R2", 10.16, 0), part("R", "R3", 15.24, 0)};
    for (SchSymbol& symbol : top.symbols) symbol.footprint = "R_0402";
    SchSheetBox box;
    box.name = "mem";
    box.position = at(20.32, -15.24);
    box.pins = {{"D[0..3]", at(20.32, -10.16)}};
    top.addSheet(box);
    top.wires = {{at(-5.08, -10.16), at(20.32, -10.16), true},
                 {at(0, -3.81), at(0, -10.16)}, {at(10.16, -3.81), at(10.16, -10.16)}, {at(15.24, -3.81), at(15.24, -10.16)}};
    top.labels = {{"D[0..3]", at(5.08, -10.16)}, {"D1", at(0, -5.08)}, {"X9", at(10.16, -5.08)}};
    Schematic& inside = top.children[0];
    inside.symbols = {part("R", "R5", 0, 0)};
    inside.symbols[0].footprint = "R_0402";
    inside.wires = {{at(-5.08, 10.16), at(10.16, 10.16), true}, {at(0, 3.81), at(0, 10.16)}};
    inside.labels = {{"D[0..3]", at(5.08, 10.16)}, {"D1", at(0, 5.08)}, {"D2", at(0, -3.81)}};

    const SchConnectivity found = findSchematicNets(top);
    bool together = false;
    for (const SchNet& net : found.nets) {
        const auto has = [&](const char* reference, const char* pin) {
            return std::find(net.pins.begin(), net.pins.end(), std::make_pair(std::string(reference), std::string(pin))) != net.pins.end();
        };
        together = together || (has("R1", "2") && has("R5", "1"));
        REQUIRE_FALSE((has("R1", "2") && has("R2", "2")));  // the bus itself joins nothing
    }
    REQUIRE(together);
    REQUIRE(count(found, "bus_member") == 2);  // X9 and the wire with no name
    REQUIRE(count(found, "sheet_pin_unused") == 0);
    REQUIRE(count(found, "sheet_pin_open") == 0);
    REQUIRE(count(found, "loose_label") == 0);
    REQUIRE(count(found, "dangling_wire") == 0);
}

TEST_CASE("A set of signals of a bus has a name: the bus that uses it carries those signals") {
    const std::map<std::string, std::string> sets = {{"CTRL", "EN PG"}, {"ALL", "CTRL D[0..1]"}, {"LOOP", "LOOP X"}};
    REQUIRE(writeOutBusAliases("CTRL", sets) == "{EN PG}");
    REQUIRE(writeOutBusAliases("PWR{CTRL SYNC}", sets) == "PWR{EN PG SYNC}");
    REQUIRE(writeOutBusAliases("{ALL}", sets) == "{EN PG D[0..1]}");  // a set inside a set
    REQUIRE(busMembers(writeOutBusAliases("{ALL}", sets)) == std::vector<std::string>{"EN", "PG", "D0", "D1"});
    REQUIRE(writeOutBusAliases("D[0..3]", sets) == "D[0..3]");
    REQUIRE(writeOutBusAliases("VCC", sets) == "VCC");
    REQUIRE(writeOutBusAliases("PWR{CTRL SYNC}", {}) == "PWR{CTRL SYNC}");
    REQUIRE(writeOutBusAliases("{LOOP}", sets).size() < 200);  // a set that names itself ends
    REQUIRE(validBusAliasName("CTRL"));
    REQUIRE_FALSE(validBusAliasName(""));
    REQUIRE_FALSE(validBusAliasName("A B"));
    REQUIRE_FALSE(validBusAliasName("A{B}"));
    REQUIRE_FALSE(validBusAliasName("D[0..1]"));

    // Top: a bus named {CTRL} goes into the sheet "pwr" through a pin of that name. R1.2 is EN at the
    // top, R5.1 is EN inside: one net. R2.2 is named CTRL on a plain wire: that is a net of its own.
    const auto build = [&](bool withSet) {
        Schematic top;
        top.symbols = {part("R", "R1", 0, 0), part("R", "R2", 10.16, 0)};
        for (SchSymbol& symbol : top.symbols) symbol.footprint = "R_0402";
        SchSheetBox box;
        box.name = "pwr";
        box.position = at(20.32, -15.24);
        box.pins = {{"{CTRL}", at(20.32, -10.16)}};
        top.addSheet(box);
        top.wires = {{at(-5.08, -10.16), at(20.32, -10.16), true}, {at(0, -3.81), at(0, -10.16)}, {at(10.16, -3.81), at(10.16, -7.62)}};
        top.labels = {{"{CTRL}", at(5.08, -10.16)}, {"EN", at(0, -5.08)}, {"CTRL", at(10.16, -5.08)}};
        Schematic& inside = top.children[0];
        inside.symbols = {part("R", "R5", 0, 0)};
        inside.symbols[0].footprint = "R_0402";
        inside.wires = {{at(-5.08, 10.16), at(10.16, 10.16), true}, {at(0, 3.81), at(0, 10.16)}};
        inside.labels = {{"{CTRL}", at(5.08, 10.16)}, {"EN", at(0, 5.08)}};
        if (withSet) inside.busAliases = {{"CTRL", "EN PG"}};  // written on a lower sheet, it holds for all
        return top;
    };
    const auto joined = [&](const SchConnectivity& found, const char* a, const char* pa, const char* b, const char* pb) {
        for (const SchNet& net : found.nets) {
            const auto has = [&](const char* reference, const char* pin) {
                return std::find(net.pins.begin(), net.pins.end(), std::make_pair(std::string(reference), std::string(pin))) != net.pins.end();
            };
            if (has(a, pa) && has(b, pb)) return true;
        }
        return false;
    };
    const Schematic with = build(true);
    const SchConnectivity found = findSchematicNets(with);
    REQUIRE(joined(found, "R1", "2", "R5", "1"));
    REQUIRE(count(found, "bus_member") == 0);
    REQUIRE(count(found, "sheet_pin_unused") == 0);
    // The plain wire named CTRL keeps that name as a net.
    REQUIRE(std::any_of(found.nets.begin(), found.nets.end(), [](const SchNet& net) { return net.name == "CTRL"; }));
    // The drawing itself is left as it was written.
    REQUIRE(with.labels[0].net == "{CTRL}");
    REQUIRE(busAliases(with) == std::map<std::string, std::string>{{"CTRL", "EN PG"}});

    // Without the set the name in braces is one signal called CTRL: EN is no net of that bus.
    const SchConnectivity without = findSchematicNets(build(false));
    REQUIRE_FALSE(joined(without, "R1", "2", "R5", "1"));

    // Set for the whole drawing: kept on the top sheet only.
    Schematic moved = build(true);
    setBusAliases(moved, {{"CTRL", "EN PG"}, {"NEW", "A B"}});
    REQUIRE(moved.busAliases.size() == 2);
    REQUIRE(moved.children[0].busAliases.empty());
    REQUIRE(joined(findSchematicNets(moved), "R1", "2", "R5", "1"));

    // The sets are kept in the file, each with the sheet it is written on.
    Board board;
    board.schematic = build(true);
    board.schematic.busAliases = {{"TOP", "A B"}};
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.schematic.busAliases == std::map<std::string, std::string>{{"TOP", "A B"}});
    REQUIRE(loaded.schematic.children[0].busAliases == std::map<std::string, std::string>{{"CTRL", "EN PG"}});
    REQUIRE(joined(findSchematicNets(loaded.schematic), "R1", "2", "R5", "1"));
    REQUIRE(io::writeBoard(Board{}).find("bus_aliases") == std::string::npos);

    // A bare name of a set on a bus stands for its signals too.
    Schematic bare = build(true);
    bare.labels[0].net = "CTRL";
    bare.boxes[0].pins[0].name = "CTRL";
    bare.children[0].labels[0].net = "CTRL";
    REQUIRE(joined(findSchematicNets(bare), "R1", "2", "R5", "1"));
}

TEST_CASE("One drawing used as two sheets stays the same on both") {
    Schematic top;
    SchSheetBox left;
    left.name = "left";
    left.position = at(0, 0);
    left.pins = {{"IN", at(0, 5.08)}};
    top.addSheet(left);
    top.children[0].symbols = {part("R", "R1", 0, 0), part("C", "C1", 10.16, 0)};
    top.children[0].labels = {{"IN", at(0, 3.81)}};
    SchSheetBox right = left;
    right.name = "right";
    right.position = at(50.8, 0);
    right.pins = {{"IN", at(50.8, 5.08)}};
    right.copyOf = "left";
    top.addSheet(right);

    repeatSheets(top);
    REQUIRE(top.children[1].symbols.size() == 2);
    CHECK(top.children[1].symbols[0].reference == "R2");  // references of its own
    CHECK(top.children[1].symbols[1].reference == "C2");
    CHECK(top.children[1].labels.size() == 1);
    CHECK(top.children[0].symbols[0].id == top.children[1].symbols[0].id);
    CHECK(top.children[0].symbols[0].id != 0);

    // Drawn on the second: a part taken away, one added, a value changed. The first follows and keeps its references.
    Schematic& second = top.children[1];
    second.symbols.erase(second.symbols.begin());      // R2 goes
    second.symbols[0].value = "100n";
    second.symbols.push_back(part("R", "R9", 20.32, 0));
    second.wires = {{at(10.16, 3.81), at(20.32, 3.81)}};
    repeatSheets(top, {1});
    const Schematic& first = top.children[0];
    REQUIRE(first.symbols.size() == 2);
    CHECK(first.symbols[0].reference == "C1");
    CHECK(first.symbols[0].value == "100n");
    CHECK(first.symbols[1].reference == "R10");        // the next free one of the whole drawing
    CHECK(first.wires.size() == 1);
    CHECK(second.symbols[1].reference == "R9");
    CHECK(count(findSchematicNets(top), "duplicate_reference") == 0);

    // The pins of the boxes go together: one added to the copy appears on the first box and one added
    // to the first on the copy, each where it stands on its own box.
    top.boxes[1].pins.push_back({"OUT", at(50.8, 2.54)});
    top.boxes[0].pins.push_back({"EN", at(0, 7.62)});
    repeatSheets(top);
    REQUIRE(top.boxes[0].pins.size() == 3);
    REQUIRE(top.boxes[1].pins.size() == 3);
    CHECK(top.boxes[0].pins[1].name == "EN");
    CHECK(top.boxes[0].pins[2].at == at(0, 2.54));        // OUT, moved over to the first box
    CHECK(top.boxes[1].pins[1].at == at(50.8, 7.62));     // EN on the copy
    CHECK(top.boxes[1].pins[0].at == at(50.8, 5.08));     // IN stayed where it was
    // A pin taken off one box goes off the other too and does not come back with the next drawing.
    CHECK_FALSE(removeSheetPin(top, 1, "NOPE"));
    REQUIRE(removeSheetPin(top, 1, "EN"));
    repeatSheets(top);
    REQUIRE(top.boxes[0].pins.size() == 2);
    REQUIRE(top.boxes[1].pins.size() == 2);
    CHECK(top.boxes[0].pins[1].name == "OUT");
    CHECK(top.boxes[1].pins[0].name == "IN");
    // A box under another name is followed by those that repeat it; a taken name is refused.
    CHECK_FALSE(renameSheetBox(top, 0, "right"));
    REQUIRE(renameSheetBox(top, 0, "channel A"));
    CHECK(top.boxes[1].copyOf == "channel A");
    second.symbols[0].value = "220n";
    repeatSheets(top, {1});
    CHECK(top.children[0].symbols[0].value == "220n");
    REQUIRE(renameSheetBox(top, 0, "left"));

    // The file keeps the tie; a sheet whose head is gone is a sheet of its own.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic = top;
    Schematic loaded = io::readBoard(io::writeBoard(board)).schematic;
    REQUIRE(loaded.boxes[1].copyOf == "left");
    REQUIRE(loaded.children[1].symbols[0].id == top.children[1].symbols[0].id);
    loaded.removeSheet(0);
    loaded.children[0].symbols.clear();
    repeatSheets(loaded, {0});
    REQUIRE(loaded.children[0].symbols.empty());
}

TEST_CASE("Sheets in sheets are one circuit") {
    // Top sheet: R1 from +5V down to the pin IN of the sheet "filter"; its pin OUT goes to R3.
    Schematic top;
    top.symbols = {part("R", "R1", 0, 0), part("PWR", "#PWR1", 0, 3.81), part("R", "R3", 60.96, -8.89), part("GND", "#PWR2", 60.96, -12.7)};
    SchSheetBox box;
    box.name = "filter";
    box.position = at(10.16, -12.7);
    box.pins = {{"IN", at(10.16, -5.08)}, {"OUT", at(50.8, -5.08)}, {"SPARE", at(50.8, -10.16)}};
    const int index = top.addSheet(box);
    REQUIRE(index == 0);
    top.wires = {{at(0, -3.81), at(0, -5.08)}, {at(0, -5.08), at(10.16, -5.08)},          // R1.2 to IN
                 {at(50.8, -5.08), at(60.96, -5.08)}};                                    // OUT to R3.1
    // Inside: R2 between the net names IN and OUT, a capacitor from OUT to ground, a name of its own.
    Schematic& inside = top.children[0];
    REQUIRE(inside.sheet.title == "filter");
    inside.symbols = {part("R", "R2", 0, 0), part("C", "C1", 20.32, 0), part("GND", "#PWR3", 20.32, -3.81)};
    inside.labels = {{"IN", at(0, 3.81)}, {"OUT", at(0, -3.81)}, {"MID", at(20.32, 3.81)}};
    inside.wires = {{at(0, -3.81), at(0, -7.62)}, {at(0, -7.62), at(20.32, -7.62)}};  // leads nowhere near C1: a wire into the open

    SchConnectivity connectivity = findSchematicNets(top);
    const auto pinsOf = [&](const std::string& name) {
        std::vector<std::string> pins;
        for (const SchNet& net : connectivity.nets) {
            if (net.name == name) {
                for (const auto& [reference, pin] : net.pins) pins.push_back(reference + "." + pin);
            }
        }
        return pins;
    };
    // The pin IN carries R1.2 to R2.1; OUT carries R2.2 to R3.1. Unnamed nets take the name of the sheet pin.
    REQUIRE(pinsOf("filter/IN") == std::vector<std::string>{"R1.2", "R2.1"});
    REQUIRE(pinsOf("filter/OUT") == std::vector<std::string>{"R2.2", "R3.1"});
    // A net name inside a sheet is known there only; ground is known everywhere.
    REQUIRE(pinsOf("filter/MID") == std::vector<std::string>{"C1.1"});
    REQUIRE(pinsOf("GND") == std::vector<std::string>{"C1.2", "R3.2"});
    // What is wrong is told with the sheet it is on.
    REQUIRE(count(connectivity, "sheet_pin_open") == 1);    // SPARE has no wire
    REQUIRE(count(connectivity, "sheet_pin_unused") == 1);  // and no net name inside
    REQUIRE(count(connectivity, "dangling_wire") == 1);
    for (const SchProblem& problem : connectivity.problems) {
        if (problem.type == "dangling_wire") {
            REQUIRE(problem.sheet == "filter");
            REQUIRE(problem.at == at(20.32, -7.62));
        }
        if (problem.type == "sheet_pin_open") {
            REQUIRE(problem.sheet.empty());
            REQUIRE(problem.at == at(50.8, -10.16));
        }
    }
    REQUIRE(count(connectivity, "unconnected_pin") == 0);

    // The same reference on two sheets is found; the next free one counts all sheets.
    REQUIRE(count(connectivity, "duplicate_reference") == 0);
    REQUIRE(flattenSchematic(top).nextReference("R") == "R4");
    REQUIRE(countSheets(top) == 2);
    REQUIRE(sheetPathName(top, {0}) == "filter");
    REQUIRE(top.sheetAt({0}) == &top.children[0]);
    REQUIRE(top.sheetAt({3}) == nullptr);
    inside.symbols[0].reference = "R1";
    REQUIRE(count(findSchematicNets(top), "duplicate_reference") == 1);
    inside.symbols[0].reference = "R2";

    // The board gets the parts of all sheets.
    const io::Netlist netlist = io::schematicNetlist(top);
    REQUIRE(netlist.components.size() == 4);

    // A sheet in a sheet in a sheet, kept in the file; the picture of a sheet shows its boxes and its number.
    SchSheetBox deeper;
    deeper.name = "stage";
    deeper.position = at(40.64, 0);
    inside.addSheet(deeper);
    inside.children[0].symbols = {part("R", "R9", 0, 0)};
    REQUIRE(countSheets(top) == 3);
    REQUIRE(sheetPathName(top, {0, 0}) == "filter/stage");
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic = top;
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.schematic.boxes == top.boxes);
    REQUIRE(loaded.schematic.children.size() == 1);
    REQUIRE(loaded.schematic.children[0].children[0].symbols[0].reference == "R9");
    const std::string svg = io::renderSchematicSvg(top, io::drawingStyle(), "amp");
    REQUIRE(svg.find(">filter<") != std::string::npos);
    REQUIRE(svg.find(">SPARE<") != std::string::npos);
    top.frame = builtinFrame("ctrlEDA full");
    REQUIRE(io::renderSchematicSvg(top, io::drawingStyle(), "amp", 2, 3).find(">2 / 3<") != std::string::npos);

    top.removeSheet(0);
    REQUIRE(top.children.empty());
    REQUIRE(countSheets(top) == 1);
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
    const std::string kicad = R"kicad((kicad_symbol_lib (version 20231120) (generator "test")
      (symbol "Regulator" (pin_names (offset 0.254)) (exclude_from_sim no) (in_bom yes) (on_board yes)
        (property "Reference" "U" (at -3.81 3.175 0) (effects (font (size 1.27 1.27))))
        (property "Value" "Regulator" (at 0 3.175 0))
        (property "Footprint" "Package_TO_SOT_SMD:SOT-23" (at 0 5.715 0))
        (property "Datasheet" "https://example.com/reg.pdf" (at 0 0 0))
        (property "Manufacturer" "Example Semi" (at 0 0 0))
        (property "Part Number" "REG1117" (at 0 0 0))
        (property "Iout (A)" "0.8" (at 0 0 0))
        (property "Automotive" "~" (at 0 0 0))
        (property "ki_fp_filters" "SOT*" (at 0 0 0))
        (symbol "Regulator_0_1"
          (rectangle (start -5.08 1.905) (end 5.08 -5.08) (stroke (width 0.254) (type default)) (fill (type background)))
          (polyline (pts (xy -1 -1) (xy 0 -2) (xy 1 -1)) (stroke (width 0)) (fill (type none)))
          (circle (center 0 0) (radius 0.5) (stroke (width 0)) (fill (type outline))))
        (symbol "Regulator_1_1"
          (pin power_in line (at -7.62 0 0) (length 2.54) (name "VI" (effects (font (size 1.27 1.27)))) (number "3" (effects (font (size 1.27 1.27)))))
          (pin power_in line (at 0 -7.62 90) (length 2.54) (name "GND") (number "1"))
          (pin power_out line (at 7.62 0 180) (length 2.54) hide (name "~") (number "2"))))
      (symbol "Regulator_3V3" (extends "Regulator")
        (property "Reference" "U" (at 0 0 0))
        (property "Footprint" "" (at 0 0 0)))
      (symbol "GND" (power) (pin_names (offset 0))
        (property "Reference" "#PWR" (at 0 -6.35 0))
        (symbol "GND_0_1" (polyline (pts (xy 0 0) (xy 0 -1.27) (xy 1.27 -1.27)) (stroke (width 0)) (fill (type none))))
        (symbol "GND_1_1" (pin power_in line (at 0 0 270) (length 0) (name "GND") (number "1"))))
    ))kicad";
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
    // A body filled with the "background" colour is an ordinary body here;
    // only a shape filled with the line colour is a filled one.
    REQUIRE_FALSE(regulator.graphics[0].filled);
    REQUIRE(regulator.graphics[3].filled);
    REQUIRE(regulator.pins[0].hidden == false);
    REQUIRE(regulator.pins[2].hidden);
    // What the library says about the part comes along as fields.
    REQUIRE(regulator.value == "Regulator");
    REQUIRE(regulator.fields.at("datasheet") == "https://example.com/reg.pdf");
    REQUIRE(regulator.fields.at("manufacturer") == "Example Semi");
    REQUIRE(regulator.fields.at("mpn") == "REG1117");
    REQUIRE(regulator.fields.at("Iout (A)") == "0.8");
    REQUIRE(regulator.fields.count("ki_fp_filters") == 0);

    // A derived symbol has the drawing and the pins of its parent.
    REQUIRE(symbols[1].name == "Regulator_3V3");
    REQUIRE(symbols[1].pins.size() == 3);
    REQUIRE(symbols[1].footprint == "SOT-23");
    REQUIRE(symbols[2].power);
    REQUIRE(symbols[2].prefix == "#PWR");

    REQUIRE_THROWS(io::importKicadSymbols("(kicad_pcb)"));
}

TEST_CASE("A polygon of a symbol and of a sheet stays one shape") {
    // From a KiCad library: a filled triangle (the body of a diode) and a closed outline come as polygons,
    // an open polyline stays lines.
    const std::vector<SymbolDef> symbols = io::importKicadSymbols(R"((kicad_symbol_lib (version 20231120)
      (symbol "D" (property "Reference" "D" (at 0 0 0)) (property "Value" "D" (at 0 0 0))
        (symbol "D_0_1"
          (polyline (pts (xy 1.27 1.27) (xy 1.27 -1.27) (xy -1.27 0) (xy 1.27 1.27)) (stroke (width 0.254) (type default)) (fill (type outline)))
          (polyline (pts (xy -2 2) (xy 2 2) (xy 2 3) (xy -2 3) (xy -2 2)) (stroke (width 0.254) (type default)) (fill (type none)))
          (polyline (pts (xy -1.27 1.27) (xy -1.27 -1.27)) (stroke (width 0.254) (type default)) (fill (type none))))
        (symbol "D_1_1" (pin passive line (at -3.81 0 0) (length 2.54) (name "K") (number "1"))
                        (pin passive line (at 3.81 0 180) (length 2.54) (name "A") (number "2")))))
    )");
    REQUIRE(symbols.size() == 1);
    REQUIRE(symbols[0].graphics.size() == 3);
    const SymbolGraphic& triangle = symbols[0].graphics[0];
    REQUIRE(triangle.kind == SymbolGraphic::Kind::Polygon);
    REQUIRE(triangle.filled);
    REQUIRE(triangle.points.size() == 3);  // the point that closes the shape is not kept twice
    REQUIRE(triangle.points[2] == Point{-fromMm(1.27), 0});
    REQUIRE(symbols[0].graphics[1].kind == SymbolGraphic::Kind::Polygon);
    REQUIRE_FALSE(symbols[0].graphics[1].filled);
    REQUIRE(symbols[0].graphics[1].points.size() == 4);
    REQUIRE(symbols[0].graphics[2].kind == SymbolGraphic::Kind::Line);
    REQUIRE(graphicCorners(triangle).size() == 3);

    // On a sheet, in the file and in the picture.
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic.symbols = {makeSchSymbol(board.schematic, symbols[0])};
    board.schematic.symbols[0].position = {fromMm(25.4), fromMm(25.4)};
    board.schematic.symbols[0].rotation = 90;
    SymbolGraphic shape;
    shape.kind = SymbolGraphic::Kind::Polygon;
    shape.points = {{0, 0}, {fromMm(10), 0}, {fromMm(10), fromMm(5)}, {fromMm(4), fromMm(8)}};
    shape.a = shape.points[0];
    shape.filled = true;
    shape.colour = "#1e90ff";
    board.schematic.drawings = {shape};
    const Board loaded = io::readBoard(io::writeBoard(board));
    const SymbolGraphic& kept = loaded.schematic.symbols[0].symbol.graphics[0];
    REQUIRE(kept.kind == SymbolGraphic::Kind::Polygon);
    REQUIRE(kept.filled);
    REQUIRE(kept.points == triangle.points);
    REQUIRE(loaded.schematic.drawings.size() == 1);
    REQUIRE(loaded.schematic.drawings[0].kind == SymbolGraphic::Kind::Polygon);
    REQUIRE(loaded.schematic.drawings[0].points == shape.points);
    REQUIRE(loaded.schematic.drawings[0].filled);
    const std::string svg = io::renderSchematicSvg(loaded.schematic);
    REQUIRE(std::count(svg.begin(), svg.end(), '\n') > 5);
    std::size_t polygons = 0;
    for (std::size_t at = svg.find("<polygon"); at != std::string::npos; at = svg.find("<polygon", at + 1)) ++polygons;
    REQUIRE(polygons == 3);  // two of the symbol, one of the sheet
    REQUIRE(svg.find("<circle cx=\"25.4\"") == std::string::npos);  // nothing of it is taken for a circle
    // The symbol is turned by 90 degrees: its triangle's corner (-1.27, 0) lies 1.27 below the middle of the part.
    const Point turned = symbolPoint(loaded.schematic.symbols[0], kept.points[2]);
    REQUIRE(turned == Point{fromMm(25.4), fromMm(25.4) - fromMm(1.27)});
    // Moved as a whole, every corner goes along.
    SymbolGraphic moved = shape;
    moveGraphic(moved, {fromMm(1), -fromMm(2)});
    REQUIRE(moved.points[3] == Point{fromMm(5), fromMm(6)});
    // A shape of fewer than three corners in a file is no shape and is left out.
    std::string text = io::writeBoard(board);
    Board odd = board;
    odd.schematic.drawings[0].points.resize(2);
    REQUIRE(io::readBoard(io::writeBoard(odd)).schematic.drawings.empty());
}

TEST_CASE("An arc of a symbol stays an arc") {
    // Half a circle over the line from (-1, 0) to (1, 0): its middle is one above, its points one from the centre.
    const Point a{fromMm(-1), 0}, b{fromMm(1), 0};
    REQUIRE(arcMiddle(a, b, fromMm(1)) == Point{0, fromMm(1)});
    REQUIRE(arcMiddle(a, b, -fromMm(1)) == Point{0, -fromMm(1)});
    REQUIRE(arcBow(a, b, {0, fromMm(1)}) == fromMm(1));
    const std::vector<Point> curve = arcPoints(a, b, fromMm(1));
    REQUIRE(curve.size() > 8);
    REQUIRE(curve.front() == a);
    REQUIRE(curve.back() == b);
    for (Point p : curve) {
        REQUIRE(std::abs(std::hypot(static_cast<double>(p.x), static_cast<double>(p.y)) - 1e6) < 10);
        REQUIRE(p.y >= 0);
    }

    // From a KiCad library the arc comes as one arc, is kept in the file and drawn as a true arc.
    const std::vector<SymbolDef> symbols = io::importKicadSymbols(R"((kicad_symbol_lib (version 20231120)
      (symbol "Lamp" (property "Reference" "H" (at 0 0 0)) (property "Value" "Lamp" (at 0 0 0))
        (symbol "Lamp_0_1" (arc (start -1 0) (mid 0 -1) (end 1 0) (stroke (width 0.254) (type default)) (fill (type none))))
        (symbol "Lamp_1_1" (pin passive line (at -3.54 0 0) (length 2.54) (name "~") (number "1")))))
    )");
    REQUIRE(symbols.size() == 1);
    REQUIRE(symbols[0].graphics.size() == 1);
    REQUIRE(symbols[0].graphics[0].kind == SymbolGraphic::Kind::Arc);
    REQUIRE(symbols[0].graphics[0].radius == -fromMm(1));  // a library has Y up, as here: the arc hangs below the line
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic.symbols = {makeSchSymbol(board.schematic, symbols[0])};
    board.schematic.drawings = {{SymbolGraphic::Kind::Arc, a, b, -fromMm(2), false}};
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.schematic.symbols[0].symbol.graphics[0].kind == SymbolGraphic::Kind::Arc);
    REQUIRE(loaded.schematic.symbols[0].symbol.graphics[0].radius == -fromMm(1));
    REQUIRE(loaded.schematic.drawings[0].kind == SymbolGraphic::Kind::Arc);
    REQUIRE(loaded.schematic.drawings[0].radius == -fromMm(2));
    const std::string svg = io::renderSchematicSvg(loaded.schematic);
    REQUIRE(svg.find(" A1 1 0 0 0 ") != std::string::npos);        // the lamp: half a circle
    REQUIRE(svg.find(" A1.25 1.25 0 1 0 ") != std::string::npos);  // the drawing: more than half a circle
}

TEST_CASE("The schematic is written as a SPICE netlist") {
    REQUIRE(io::spiceValue("4k7") == "4.7k");
    REQUIRE(io::spiceValue("10k") == "10k");
    REQUIRE(io::spiceValue("1M") == "1Meg");
    REQUIRE(io::spiceValue("4R7") == "4.7");
    REQUIRE(io::spiceValue("100nF") == "100n");
    REQUIRE(io::spiceValue("2u2") == "2.2u");
    REQUIRE(io::spiceValue("BC847") == "BC847");

    // A divider from a source: V1 between IN and ground, R1 from IN to OUT, R2 from OUT to ground.
    Schematic schematic;
    schematic.symbols = {part("R", "V1", -10.16, 0), part("R", "R1", 0, 0), part("R", "R2", 10.16, 0), part("GND", "#PWR1", 20.32, -7.62),
                         part("R", "J1", 30.48, 0)};
    schematic.symbols[0].fields["spice_model"] = "DC 5";
    schematic.symbols[1].value = "4k7";
    schematic.symbols[2].value = "1M";
    schematic.labels = {{"IN", at(-10.16, 3.81)}, {"IN", at(0, 3.81)}, {"OUT", at(0, -3.81)}, {"OUT", at(10.16, 3.81)}};
    schematic.wires = {{at(-10.16, -3.81), at(-10.16, -7.62)}, {at(-10.16, -7.62), at(20.32, -7.62)}, {at(10.16, -3.81), at(10.16, -7.62)}};
    const std::string netlist = io::spiceNetlist(schematic, "divider", ".tran 1m 10m");
    REQUIRE(netlist.rfind("* divider\n", 0) == 0);
    REQUIRE(netlist.find("V1 IN 0 DC 5\n") != std::string::npos);
    REQUIRE(netlist.find("R1 IN OUT 4.7k\n") != std::string::npos);
    REQUIRE(netlist.find("R2 OUT 0 1Meg\n") != std::string::npos);
    REQUIRE(netlist.find("* J1 ") != std::string::npos);  // a connector is no SPICE element
    REQUIRE(netlist.find(".tran 1m 10m\n.end\n") != std::string::npos);
}

TEST_CASE("The names and numbers of the pins need not be written") {
    const std::vector<SymbolDef> symbols = io::importKicadSymbols(R"((kicad_symbol_lib (version 20231120)
      (symbol "Chip" (pin_numbers hide) (pin_names (offset 0.254) hide) (property "Reference" "U" (at 0 0 0)) (property "Value" "Chip" (at 0 0 0))
        (symbol "Chip_0_1" (rectangle (start -5.08 -5.08) (end 5.08 5.08)))
        (symbol "Chip_1_1" (pin input line (at -7.62 2.54 0) (length 2.54) (name "INPUT") (number "17"))
                           (pin output line (at 7.62 2.54 180) (length 2.54) (name "OUTPUT") (number "23"))
                           (pin power_in line (at 0 -7.62 90) (length 2.54) (name "GROUND") (number "31"))))
      (symbol "Open" (pin_names (offset 0.254)) (property "Reference" "U" (at 0 0 0)) (property "Value" "Open" (at 0 0 0))
        (symbol "Open_1_1" (pin input line (at -7.62 2.54 0) (length 2.54) (name "A") (number "1")))))
    )");
    REQUIRE(symbols.size() == 2);
    REQUIRE(symbols[0].hidePinNames);
    REQUIRE(symbols[0].hidePinNumbers);
    REQUIRE_FALSE(symbols[1].hidePinNames);
    REQUIRE_FALSE(symbols[1].hidePinNumbers);

    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic.symbols = {makeSchSymbol(board.schematic, symbols[0])};
    std::string svg = io::renderSchematicSvg(board.schematic);
    REQUIRE(svg.find(">INPUT<") == std::string::npos);
    REQUIRE(svg.find(">17<") == std::string::npos);
    const Board loaded = io::readBoard(io::writeBoard(board));
    REQUIRE(loaded.schematic.symbols[0].symbol.hidePinNames);
    board.schematic.symbols[0].symbol.hidePinNames = false;
    svg = io::renderSchematicSvg(board.schematic);
    REQUIRE(svg.find(">INPUT<") != std::string::npos);
    REQUIRE(svg.find(">17<") == std::string::npos);
}

TEST_CASE("What was changed on the board goes back into the schematic") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.schematic.symbols = {part("R", "R1", 0, 0), part("R", "R2", 0, -7.62), part("R", "R3", 10.16, 0), part("GND", "#PWR1", 0, -11.43)};
    board.schematic.symbols[0].value = "10k";
    board.schematic.symbols[1].value = "4k7";
    board.schematic.symbols[2].value = "1k";
    const std::map<std::string, Footprint> library = {{"R_0603", test::chip("", 0, 0)}};
    io::applyNetlist(board, io::schematicNetlist(board.schematic), library);
    REQUIRE(board.footprints.size() == 3);
    REQUIRE(io::updateSchematicFromBoard(board).changes() == 0);

    board.footprints[board.findFootprint("R1")].value = "22k";
    board.footprints[board.findFootprint("R2")].name = "R_0402";
    board.footprints[board.findFootprint("R3")].reference = "R9";  // renumbered on the board
    Footprint extra = board.footprints[0];
    extra.reference = "J1";
    extra.value = "header";
    board.footprints.push_back(extra);
    const io::SchematicUpdateReport report = io::updateSchematicFromBoard(board);
    REQUIRE(report.values == std::vector<std::string>{"R1: value 10k -> 22k"});
    REQUIRE(report.footprints.size() == 1);
    REQUIRE(report.references == std::vector<std::string>{"R3 -> R9"});
    REQUIRE(report.unknown == std::vector<std::string>{"J1"});
    REQUIRE(board.schematic.symbols[0].value == "22k");
    REQUIRE(board.schematic.symbols[1].footprint == "R_0402");
    REQUIRE(board.schematic.symbols[2].reference == "R9");
    REQUIRE(io::updateSchematicFromBoard(board).changes() == 0);

    // A part number filled in on the board and a part left out there go back too.
    board.footprints[board.findFootprint("R1")].fields["mpn"] = "RC0603FR-0722KL";
    board.footprints[board.findFootprint("R2")].doNotPlace = true;
    const io::SchematicUpdateReport more = io::updateSchematicFromBoard(board);
    REQUIRE(more.fields == std::vector<std::string>{"R1: mpn -> RC0603FR-0722KL", "R2: not placed"});
    REQUIRE(board.schematic.symbols[0].fields.at("mpn") == "RC0603FR-0722KL");
    REQUIRE(board.schematic.symbols[1].doNotPlace);
    REQUIRE(io::updateSchematicFromBoard(board).changes() == 0);

    // Looking through the fields of parts in the schematic and on the board.
    core::SchFindOptions everywhere;
    REQUIRE(core::findInSchematic(board.schematic, "0722").empty());
    everywhere.fields = true;
    REQUIRE(core::findInSchematic(board.schematic, "0722", everywhere).size() == 1);
    REQUIRE(core::findInSchematic(board.schematic, "r_0402", everywhere).size() == 1);
    // Replaced where it is found: the name of the footprint with the fields, not without them, and never emptied.
    {
        core::Schematic changed = board.schematic;
        REQUIRE(core::replaceInSchematic(changed, "0402", "0603") == 0);
        REQUIRE(core::replaceInSchematic(changed, "R_0402", "", everywhere) == 0);
        REQUIRE(core::replaceInSchematic(changed, "0402", "0603", everywhere) == 1);
        REQUIRE(changed.symbols[1].footprint == "R_0603");
    }
    REQUIRE(core::findFootprints(board, "0722") == std::vector<int>{board.findFootprint("R1")});
    REQUIRE(core::findFootprints(board, "header").size() == 1);
    REQUIRE(core::findFootprints(board, "nothing such").empty());
}

TEST_CASE("Vias and drawings are found on the board, and its texts are given another text") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int gnd = board.addNet("GND"), clk = board.addNet("CLK_OUT");
    board.vias.push_back({gnd, {fromMm(5), fromMm(5)}, fromMm(0.6), fromMm(0.3)});
    board.vias.push_back({clk, {fromMm(9), fromMm(5)}, fromMm(0.6), fromMm(0.3)});
    board.vias.push_back({gnd, {fromMm(12), fromMm(5)}, fromMm(0.6), fromMm(0.3)});
    FootprintGraphic line;
    line.kind = FootprintGraphic::Kind::Line;
    line.layer = DrawLayer::Drawings;
    line.a = {0, 0};
    line.b = {fromMm(5), 0};
    FootprintGraphic arc = line;
    arc.kind = FootprintGraphic::Kind::Arc;
    arc.layer = DrawLayer::Silkscreen;
    arc.radius = fromMm(1);
    FootprintGraphic note;
    note.kind = FootprintGraphic::Kind::Text;
    note.layer = DrawLayer::Silkscreen;
    note.text = "REV A line 2";
    note.size = fromMm(1);
    FootprintGraphic other = note;
    other.text = "A";
    board.drawings = {line, arc, note, other};

    // Vias by the name of their net.
    REQUIRE(core::findVias(board, "gnd") == std::vector<int>{0, 2});
    REQUIRE(core::findVias(board, "clk") == std::vector<int>{1});
    REQUIRE(core::findVias(board, "GND", true, true).size() == 2);
    REQUIRE(core::findVias(board, "gnd", true).empty());
    REQUIRE(core::findVias(board, "").empty());
    // Tracks by their net or by a copper layer named in full, put together by route.
    board.tracks.push_back({gnd, 0, {fromMm(1), fromMm(5)}, {fromMm(5), fromMm(5)}, fromMm(0.2)});    // 0
    board.tracks.push_back({gnd, 1, {fromMm(5), fromMm(5)}, {fromMm(5), fromMm(9)}, fromMm(0.2)});    // 1: through via 0
    board.tracks.push_back({clk, 1, {fromMm(9), fromMm(5)}, {fromMm(9), fromMm(15)}, fromMm(0.2)});   // 2
    board.tracks.push_back({gnd, 0, {fromMm(20), fromMm(5)}, {fromMm(25), fromMm(5)}, fromMm(0.2)});  // 3: apart
    Track drop = board.tracks[3];
    drop.teardrop = true;
    board.tracks.push_back(drop);                                                                      // 4
    REQUIRE(core::findTracks(board, "gnd") == std::vector<int>{0, 1, 3});
    REQUIRE(core::findTracks(board, "B.Cu") == std::vector<int>{1, 2});
    REQUIRE(core::findTracks(board, "b.cu", true).empty());
    REQUIRE(core::findTracks(board, "Cu").empty());   // a layer only named in full
    REQUIRE(core::findTracks(board, "").empty());
    // By width, in millimetres.
    board.tracks[2].width = fromMm(0.5);
    REQUIRE(core::findTracks(board, "0.5") == std::vector<int>{2});
    REQUIRE(core::findTracks(board, "0,5 mm") == std::vector<int>{2});
    REQUIRE(core::findTracks(board, " 0.2mm ") == std::vector<int>{0, 1, 3});
    REQUIRE(core::findTracks(board, "0.3").empty());
    REQUIRE(core::findTracks(board, "0.5 inch").empty());
    board.tracks[2].width = fromMm(0.2);
    REQUIRE(core::tracksByRoute(board, core::findTracks(board, "gnd")) == std::vector<std::vector<int>>{{0, 1}, {3}});
    // A layer cuts a route through a via to what lies on it.
    REQUIRE(core::tracksByRoute(board, core::findTracks(board, "F.Cu")) == std::vector<std::vector<int>>{{0}, {3}});
    board.tracks.clear();
    // Drawings by what they are or by their layer; a text is found by what it says, not as a drawing.
    REQUIRE(core::findBoardDrawings(board, "line") == std::vector<int>{0});
    REQUIRE(core::findBoardDrawings(board, "arc") == std::vector<int>{1});
    REQUIRE(core::findBoardDrawings(board, "Dwgs") == std::vector<int>{0});
    REQUIRE(core::findBoardDrawings(board, "F.SilkS") == std::vector<int>{1});
    REQUIRE(core::findBoardDrawings(board, "text").empty());
    REQUIRE(core::findBoardTexts(board, "line") == std::vector<int>{2});
    REQUIRE(core::boardDrawingKind(arc) == "arc");
    REQUIRE(core::boardDrawingKind(note) == "text");

    // Another text in the texts of the board; nothing else is touched and no text is left empty.
    Board changed = board;
    REQUIRE(core::replaceBoardTexts(changed, "REV A", "REV B") == 1);
    REQUIRE(changed.drawings[2].text == "REV B line 2");
    REQUIRE(changed.drawings[3].text == "A");
    REQUIRE(core::replaceBoardTexts(changed, "A", "", false, true) == 0);  // it would leave the text empty
    REQUIRE(changed.drawings[3].text == "A");
    REQUIRE(core::replaceBoardTexts(changed, "rev b", "REV C", true) == 0);  // capitals told apart
    REQUIRE(core::replaceBoardTexts(changed, "", "X") == 0);
    REQUIRE(core::replaceBoardTexts(changed, "nothing such", "X") == 0);
}

TEST_CASE("Two parts alike renumbered on the board are told apart by their nets") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    // Two resistors of one value: R1 from A to B, R2 from C to D.
    board.schematic.symbols = {part("R", "R1", 0, 0), part("R", "R2", 20.32, 0)};
    for (SchSymbol& symbol : board.schematic.symbols) symbol.value = "10k";
    const char* names[4] = {"A", "B", "C", "D"};
    for (int i = 0; i < 4; ++i) {
        const SchSymbol& symbol = board.schematic.symbols[static_cast<std::size_t>(i / 2)];
        board.schematic.labels.push_back({names[i], pinPosition(symbol, symbol.symbol.pins[static_cast<std::size_t>(i % 2)])});
    }
    const std::map<std::string, Footprint> library = {{"R_0603", test::chip("", 0, 0)}};
    io::applyNetlist(board, io::schematicNetlist(board.schematic), library);
    REQUIRE(board.footprints.size() == 2);
    // Both renumbered, the other way round than one would guess.
    board.footprints[board.findFootprint("R1")].reference = "R20";
    board.footprints[board.findFootprint("R2")].reference = "R10";
    const io::SchematicUpdateReport report = io::updateSchematicFromBoard(board);
    CHECK(report.unknown.empty());
    CHECK(report.references.size() == 2);
    CHECK(board.schematic.symbols[0].reference == "R20");
    CHECK(board.schematic.symbols[1].reference == "R10");
}

TEST_CASE("The names of the pins start as far inside the body as the symbol says") {
    Schematic schematic;
    SymbolDef chip = makeBoxSymbol("CHIP", "U", {{"1", "VCC", "left"}, {"2", "OUT", "right"}});
    schematic.symbols.push_back(makeSchSymbol(schematic, chip));
    const std::string usual = io::renderSchematicSvg(schematic);
    schematic.symbols[0].symbol.pinNameOffset = fromMm(2.0);
    const std::string moved = io::renderSchematicSvg(schematic);
    REQUIRE(usual != moved);
    REQUIRE(usual.find(">VCC<") != std::string::npos);
    REQUIRE(moved.find(">VCC<") != std::string::npos);
    // Kept in the file.
    Board board;
    board.schematic = schematic;
    const std::string path = (std::filesystem::temp_directory_path() / "ctrleda-pin-names.ctrlboard").string();
    io::saveBoard(board, path);
    REQUIRE(io::loadBoard(path).schematic.symbols[0].symbol.pinNameOffset == fromMm(2.0));
}

TEST_CASE("A variant shows in the schematic: parts left out are crossed, its values written") {
    Board board;
    Schematic& schematic = board.schematic;
    const std::map<std::string, SymbolDef> symbols = builtinSymbols();
    for (int i = 0; i < 2; ++i) {
        SchSymbol part = makeSchSymbol(schematic, symbols.at("R"));
        part.position = {fromMm(10.16 * i), 0};
        part.value = "10k";
        schematic.symbols.push_back(part);
    }
    board.variants.push_back({"basic", {schematic.symbols[1].reference}, {{schematic.symbols[0].reference, "22k"}}, {{schematic.symbols[0].reference, {{"mpn", "X-22K"}}}}});
    const Schematic built = board.schematicOfVariant("basic");
    REQUIRE(built.symbols[0].value == "22k");
    REQUIRE(built.symbols[0].fields.at("mpn") == "X-22K");
    REQUIRE(built.symbols[1].doNotPlace);
    REQUIRE_FALSE(schematic.symbols[1].doNotPlace);
    REQUIRE(board.schematicOfVariant("none").symbols[1].doNotPlace == false);
    // The cross of a part that is not placed is in the drawing.
    REQUIRE(io::renderSchematicSvg(schematic).find("#d64545") == std::string::npos);
    REQUIRE(io::renderSchematicSvg(built).find("#d64545") != std::string::npos);

    const std::string path = (std::filesystem::temp_directory_path() / "ctrleda-variant-fields.ctrlboard").string();
    board.shownVariant = "basic";
    io::saveBoard(board, path);
    const Board read = io::loadBoard(path);
    REQUIRE(read.variants == board.variants);
    REQUIRE(read.shownVariant == "basic");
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

TEST_CASE("One pin of a symbol can stand for several pads") {
    REQUIRE(expandPinNumber("7") == std::vector<std::string>{"7"});
    REQUIRE(expandPinNumber("A12") == std::vector<std::string>{"A12"});
    REQUIRE(expandPinNumber("[1,2,11,36-39]") == std::vector<std::string>{"1", "2", "11", "36", "37", "38", "39"});
    REQUIRE(expandPinNumber("[A1,B1]") == std::vector<std::string>{"A1", "B1"});

    // A module with one ground pin drawn for three pads: all three get the net.
    Schematic schematic;
    SchSymbol module;
    module.symbol = makeBoxSymbol("MOD", "U", {{"1", "IO", "left"}, {"[2,5-6]", "GND", "bottom"}});
    module.reference = "U1";
    module.footprint = "MOD";
    schematic.symbols = {module};
    schematic.labels = {{"GND", pinPosition(module, module.symbol.pins[1])}, {"IO", pinPosition(module, module.symbol.pins[0])}};
    const io::Netlist netlist = io::schematicNetlist(schematic);
    for (const io::NetlistNet& net : netlist.nets) {
        if (net.name == "GND") {
            REQUIRE(net.pins.size() == 3);
            REQUIRE(net.pins[2].second == "6");
        }
    }
}

TEST_CASE("The basic library is there without any file") {
    const std::map<std::string, Footprint> footprints = basicFootprints();
    const std::map<std::string, SymbolDef> symbols = basicSymbols();
    for (const char* name : {"R_0603", "C_0805", "LED_1206", "SOT-23", "SOT-223", "SOIC-8_3.9mm_P1.27mm", "TSSOP-20_4.4mm_P0.65mm",
                             "QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm", "PinHeader_1x04_P2.54mm", "PinHeader_2x05_P2.54mm",
                             "MountingHole_3.2mm_M3", "TestPoint_Pad_D1.0mm"}) {
        INFO(name);
        REQUIRE(footprints.count(name) == 1);
        REQUIRE(footprints.at(name).fields.at("license") == "CC0-1.0");
    }
    REQUIRE(footprints.at("SOIC-8_3.9mm_P1.27mm").pads.size() == 8);
    // Pins run down the left side and up the right one: 1 top left, 8 top right.
    const Footprint& soic = footprints.at("SOIC-8_3.9mm_P1.27mm");
    REQUIRE(soic.pads[0].offset.x < 0);
    REQUIRE(soic.pads[0].offset.y > 0);
    REQUIRE(soic.pads[7].offset.x > 0);
    REQUIRE(soic.pads[7].offset.y == soic.pads[0].offset.y);
    REQUIRE(footprints.at("PinHeader_2x05_P2.54mm").pads.size() == 10);
    REQUIRE(footprints.at("MountingHole_3.2mm_M3").pads[0].type == PadType::Mechanical);

    // Every connector symbol has its footprint, with a pad for every pin.
    for (const auto& [name, symbol] : symbols) {
        if (symbol.power || symbol.footprint.empty()) {
            continue;
        }
        INFO(name);
        REQUIRE(footprints.count(symbol.footprint) == 1);
        for (const SymbolPin& pin : symbol.pins) {
            const auto& pads = footprints.at(symbol.footprint).pads;
            REQUIRE(std::any_of(pads.begin(), pads.end(), [&](const Pad& pad) { return pad.name == pin.number; }));
        }
    }
    REQUIRE(symbols.count("R") == 1);
    REQUIRE(symbols.count("Conn_02x10") == 1);
}

TEST_CASE("A QFN footprint is worked out from its name and keeps its pads apart") {
    Footprint qfn;
    REQUIRE(makeQfnFootprint("QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm", qfn));
    REQUIRE(qfn.pads.size() == 33);
    REQUIRE(qfn.pads[32].width == fromMm(3.45));
    // Pad 1 is at the top of the left side, pad 9 at the left of the bottom side.
    REQUIRE(qfn.pads[0].offset.x < 0);
    REQUIRE(qfn.pads[0].offset.y == fromMm(1.75));
    REQUIRE(qfn.pads[8].offset.y < 0);
    REQUIRE(qfn.pads[8].offset.x == fromMm(-1.75));
    // No two pads closer than 0.2 mm, the corners included.
    for (std::size_t a = 0; a < qfn.pads.size(); ++a) {
        for (std::size_t b = a + 1; b < qfn.pads.size(); ++b) {
            INFO(qfn.pads[a].name << " and " << qfn.pads[b].name);
            REQUIRE(distance(padShape(qfn, qfn.pads[a]), padShape(qfn, qfn.pads[b])) >= fromMm(0.2) - 1);
        }
    }
    REQUIRE(makeQfnFootprint("WQFN-28-1EP_4x4mm_P0.4mm_EP2.7x2.7mm", qfn));
    REQUIRE(qfn.pads.size() == 29);
    REQUIRE_FALSE(makeQfnFootprint("SOIC-8", qfn));
    REQUIRE_FALSE(makeQfnFootprint("QFN-30-1EP_5x5mm_P0.5mm_EP3x3mm", qfn));  // 30 pins do not go on four sides
}

TEST_CASE("Pictures follow the chosen colours and font") {
    Schematic schematic;
    schematic.symbols = {part("R", "R1", 0, 0)};
    const std::string own = io::renderSchematicSvg(schematic);
    REQUIRE(own.find("osifont") != std::string::npos);
    // The body of a resistor as KiCad draws it: a box with sharp corners, lines of 0.254 mm.
    REQUIRE(own.find("rx=") == std::string::npos);
    REQUIRE(own.find("stroke-width=\"0.254\"") != std::string::npos);
    REQUIRE(own.find("stroke-linejoin=\"miter\"") != std::string::npos);
    REQUIRE(own.find(io::drawingStyle("ctrleda").wire) != std::string::npos);

    io::DrawingStyle classic = io::drawingStyle("classic");
    classic.font = "Osifont";
    const std::string other = io::renderSchematicSvg(schematic, classic);
    REQUIRE(other.find("'Osifont'") != std::string::npos);
    REQUIRE(other.find(classic.paper) != std::string::npos);
    REQUIRE(other != own);

    // An unknown id gives ctrlEDA's own style; the two styles differ.
    REQUIRE(io::drawingStyle("nothing").id == "ctrleda");
    REQUIRE(io::drawingStyle("classic").front != io::drawingStyle("ctrleda").front);
    REQUIRE(io::drawingStyleIds() == std::vector<std::string>{"ctrleda", "kicad", "classic", "workshop", "workshop-dark", "blueprint", "paper", "graphite"});
    // KiCad's colours, as KiCad comes: dark red bodies on pale yellow, green wires.
    const io::DrawingStyle& kicad = io::drawingStyle("kicad");
    REQUIRE(kicad.symbol == "#840000");
    REQUIRE(kicad.symbolFill == "#ffffc2");
    REQUIRE(kicad.wire == "#008400");
    const std::string drawn = io::renderSchematicSvg(schematic, kicad);
    REQUIRE(drawn.find("#ffffc2") != std::string::npos);
    REQUIRE(drawn.find("stroke-width=\"0.1524\"") != std::string::npos);   // KiCad's wires of 6 mil
    // The workshop: dark blue wires and burnt orange symbols on white, the board on black with blue top copper.
    const io::DrawingStyle& workshop = io::drawingStyle("workshop");
    REQUIRE(workshop.paper == "#ffffff");
    REQUIRE(workshop.wire == "#1f3c88");
    REQUIRE(workshop.canvas == "#000000");
    REQUIRE(workshop.front != workshop.back);
    // Its four other schematic colours keep its board.
    for (const char* id : {"workshop-dark", "blueprint", "paper", "graphite"}) {
        const io::DrawingStyle& other = io::drawingStyle(id);
        REQUIRE(other.id == id);
        REQUIRE(other.paper != workshop.paper);
        REQUIRE(other.canvas == workshop.canvas);
        REQUIRE(other.front == workshop.front);
    }

    // Every colour and size may be changed; what was changed is kept as a short list and read back.
    io::DrawingStyle mine = io::drawingStyle("ctrleda");
    REQUIRE(io::styleChanges(mine, io::drawingStyle("ctrleda")).empty());
    mine.pinName = "#123456";
    mine.inner[2] = "#abcdef";
    mine.wireWidth = 0.4;
    mine.referenceSize = 2.0;
    const std::string changes = io::styleChanges(mine, io::drawingStyle("ctrleda"));
    REQUIRE(changes.find("\"pinName\":\"#123456\"") != std::string::npos);
    REQUIRE(changes.find("\"inner3\":\"#abcdef\"") != std::string::npos);
    const io::DrawingStyle back = io::styleWithChanges(io::drawingStyle("ctrleda"), changes);
    REQUIRE(back.pinName == "#123456");
    REQUIRE(back.inner[2] == "#abcdef");
    REQUIRE(back.wireWidth == 0.4);
    REQUIRE(back.referenceSize == 2.0);
    REQUIRE(back.wire == mine.wire);
    REQUIRE(io::styleChanges(back, io::drawingStyle("ctrleda")) == changes);
    // Nonsense is left out: an unknown key, a colour that is not one, a size of nothing.
    const io::DrawingStyle safe = io::styleWithChanges(io::drawingStyle("ctrleda"), R"({"nothing":"#000000","wire":"green","busWidth":0,"pin":"#00ff00"})");
    REQUIRE(safe.wire == io::drawingStyle("ctrleda").wire);
    REQUIRE(safe.busWidth == io::drawingStyle("ctrleda").busWidth);
    REQUIRE(safe.pin == "#00ff00");
    REQUIRE(io::styleWithChanges(io::drawingStyle("kicad"), "not json").wire == "#008400");
    // The changed colours and sizes are those the picture is drawn with.
    io::DrawingStyle lettered = back;
    lettered.font = "DejaVu Sans";   // a font of the system: the texts stay texts, their sizes can be read
    const std::string changed = io::renderSchematicSvg(schematic, lettered);
    REQUIRE(changed.find("stroke-width=\"0.4\"") != std::string::npos);
    REQUIRE(changed.find("font-size=\"2\"") != std::string::npos);
}

namespace {

// A two-pin part whose pins have the given types.
SchSymbol typed(const std::string& reference, double x, double y, PinType first, PinType second) {
    SchSymbol symbol = part("R", reference, x, y);
    symbol.symbol.pins[0].type = first;
    symbol.symbol.pins[1].type = second;
    return symbol;
}

}  // namespace

TEST_CASE("The schematic is checked by what its pins are") {
    // U1 pin 2 down to U2 pin 1, U2 pin 2 down to U3 pin 1.
    Schematic schematic;
    schematic.symbols = {typed("U1", 0, 20.32, PinType::PowerIn, PinType::Output), typed("U2", 0, 0, PinType::Output, PinType::Input),
                         typed("U3", 0, -20.32, PinType::Input, PinType::NoConnect)};
    schematic.wires.push_back({at(0, 16.51), at(0, 3.81)});      // output to output
    schematic.wires.push_back({at(0, -3.81), at(0, -16.51)});    // input to input
    schematic.labels = {{"VCC", at(0, 24.13)}};                 // a name on the supply pin, but no supply
    SchConnectivity found = findSchematicNets(schematic);
    REQUIRE(count(found, "output_conflict") == 1);
    REQUIRE(count(found, "input_not_driven") == 1);
    REQUIRE(count(found, "power_not_driven") == 1);
    REQUIRE(count(found, "no_connect_connected") == 0);   // U3.2 is alone: reported as unconnected only

    // A power symbol supplies; an output on the input net drives it; the pin that must stay open gets a wire.
    schematic.symbols.push_back(part("PWR", "#PWR1", 0, 24.13));
    schematic.symbols[1].symbol.pins[0].type = PinType::Input;
    schematic.symbols[2].symbol.pins[0].type = PinType::Bidirectional;
    schematic.symbols.push_back(typed("R9", 10.16, -40.64, PinType::Passive, PinType::Passive));
    schematic.wires.push_back({at(0, -24.13), at(10.16, -24.13)});
    schematic.wires.push_back({at(10.16, -24.13), at(10.16, -36.83)});
    found = findSchematicNets(schematic);
    REQUIRE(count(found, "output_conflict") == 0);
    REQUIRE(count(found, "input_not_driven") == 0);
    REQUIRE(count(found, "power_not_driven") == 0);
    REQUIRE(count(found, "no_connect_connected") == 1);

    // Pins without a type are never complained about, and the type is kept in the file.
    Board board;
    board.schematic = schematic;
    const Board again = io::readBoard(io::writeBoard(board));
    REQUIRE(again.schematic.symbols[0].symbol.pins[0].type == PinType::PowerIn);
    REQUIRE(again.schematic.symbols[3].symbol.pins[0].type == PinType::Unspecified);
}

TEST_CASE("Parts are numbered: the new ones, or all of them from the top left") {
    Schematic schematic;
    schematic.symbols = {part("R", "R?", 50.8, 0), part("R", "R2", 0, 0), part("C", "C?", 0, 20.32), part("R", "R?", 0, 40.64),
                         part("GND", "#PWR1", 0, -3.81)};
    // Only the new ones: they take the free numbers, in reading order.
    std::map<std::string, std::string> changed = annotateSchematic(schematic, false);
    REQUIRE(schematic.symbols[3].reference == "R1");
    REQUIRE(schematic.symbols[0].reference == "R3");
    REQUIRE(schematic.symbols[1].reference == "R2");
    REQUIRE(schematic.symbols[2].reference == "C1");
    REQUIRE(schematic.symbols[4].reference == "#PWR1");
    REQUIRE(annotateSchematic(schematic, false).empty());

    // All again: top to bottom, left to right.
    changed = annotateSchematic(schematic, true);
    REQUIRE(schematic.symbols[3].reference == "R1");
    REQUIRE(schematic.symbols[1].reference == "R2");
    REQUIRE(schematic.symbols[0].reference == "R3");
    REQUIRE(changed.empty());
    schematic.symbols[1].position = at(0, 60.96);     // R2 moves to the very top
    changed = annotateSchematic(schematic, true);
    REQUIRE(changed == std::map<std::string, std::string>{{"R2", "R1"}, {"R1", "R2"}});
    REQUIRE(schematic.symbols[1].reference == "R1");
}

TEST_CASE("Wires stay level and upright when what they hang on is moved") {
    const Coord g = kSchematicGrid;
    const auto square = [](const std::vector<SchWire>& wires) {
        return std::all_of(wires.begin(), wires.end(), [](const SchWire& w) { return w.a.x == w.b.x || w.a.y == w.b.y; });
    };
    // A level wire between two pins; the pin on the right goes up: a step in the middle.
    {
        const std::vector<SchWire> wires = {{{0, 0}, {4 * g, 0}}};
        const auto moved = stretchWires(wires, {0}, {{4 * g, 0}}, {{0, 0}}, {0, 2 * g});
        REQUIRE(moved.size() == 3);
        CHECK(square(moved));
        CHECK(moved[0].a == Point{2 * g, 2 * g});
        CHECK(moved[0].b == Point{4 * g, 2 * g});
        CHECK(moved[2].b == Point{0, 0});
        // Along the wire it only gets longer.
        const auto longer = stretchWires(wires, {0}, {{4 * g, 0}}, {{0, 0}}, {g, 0});
        REQUIRE(longer.size() == 1);
        CHECK(longer[0].b == Point{5 * g, 0});
    }
    // The far end meets an upright wire: it slides along it and no step is needed.
    {
        const std::vector<SchWire> wires = {{{0, 0}, {4 * g, 0}}, {{0, 0}, {0, -3 * g}}};
        const auto moved = stretchWires(wires, {0, 0}, {{4 * g, 0}}, {{0, -3 * g}}, {0, g});
        REQUIRE(moved.size() == 2);
        CHECK(moved[0].a == Point{0, g});
        CHECK(moved[1].a == Point{0, g});
        CHECK(moved[1].b == Point{0, -3 * g});
    }
    // A wire moved whole takes the ends of its neighbours along and stays joined to a pin it sat on.
    {
        const std::vector<SchWire> wires = {{{0, 0}, {4 * g, 0}}, {{4 * g, 0}, {4 * g, 3 * g}}};
        const auto moved = stretchWires(wires, {1, 0}, {}, {{0, 0}}, {0, -g});
        CHECK(square(moved));
        CHECK(moved[0].a == Point{0, -g});
        CHECK(moved[1].a == Point{4 * g, -g});
        CHECK(moved[1].b == Point{4 * g, 3 * g});
        REQUIRE(moved.size() == 3);
        CHECK(moved[2].a == Point{0, 0});
        CHECK(moved[2].b == Point{0, -g});
    }
    // Tidying: pieces in a line become one wire, empty ones go, the nets stay.
    Schematic schematic;
    schematic.wires = {{{0, 0}, {2 * g, 0}}, {{2 * g, 0}, {5 * g, 0}}, {{g, 0}, {g, 0}}, {{5 * g, 0}, {5 * g, 2 * g}}, {{0, g}, {2 * g, g}}};
    CHECK(tidyWires(schematic));
    REQUIRE(schematic.wires.size() == 3);
    CHECK(schematic.wires[0].a == Point{0, 0});
    CHECK(schematic.wires[0].b == Point{5 * g, 0});
    CHECK_FALSE(tidyWires(schematic));
}

TEST_CASE("The reference and the value of a part can be moved and are kept in the file") {
    Schematic schematic;
    SchSymbol part = makeSchSymbol(schematic, builtinSymbols().at("R"));
    part.position = {fromMm(25.4), fromMm(25.4)};
    const SymbolTexts before = symbolTexts(part);
    part.referenceShift = {fromMm(2.54), fromMm(-1.27)};
    const SymbolTexts after = symbolTexts(part);
    CHECK(after.reference == Point{before.reference.x + fromMm(2.54), before.reference.y - fromMm(1.27)});
    CHECK(after.value == before.value);
    Board board;
    board.schematic.symbols.push_back(part);
    const Board back = io::readBoard(io::writeBoard(board));
    CHECK(back.schematic.symbols[0].referenceShift == part.referenceShift);
    CHECK(back.schematic.symbols[0].valueShift == Point{});
}

TEST_CASE("A part of several units is placed unit by unit under one reference") {
    // A dual op-amp as KiCad writes it: two units of three pins, and a third for the supply.
    const std::string text = R"((kicad_symbol_lib (version 20231120)
  (symbol "DUAL" (property "Reference" "U" (at 0 0 0)) (property "Value" "DUAL" (at 0 0 0)) (property "Footprint" "Package_SO:SOIC-8" (at 0 0 0))
    (symbol "DUAL_1_1"
      (polyline (pts (xy -5.08 5.08) (xy 5.08 0) (xy -5.08 -5.08) (xy -5.08 5.08)))
      (pin output line (at 7.62 0 180) (length 2.54) (name "~") (number "1"))
      (pin input line (at -7.62 -2.54 0) (length 2.54) (name "-") (number "2"))
      (pin input line (at -7.62 2.54 0) (length 2.54) (name "+") (number "3")))
    (symbol "DUAL_2_1"
      (polyline (pts (xy -5.08 5.08) (xy 5.08 0) (xy -5.08 -5.08) (xy -5.08 5.08)))
      (pin input line (at -7.62 2.54 0) (length 2.54) (name "+") (number "5"))
      (pin input line (at -7.62 -2.54 0) (length 2.54) (name "-") (number "6"))
      (pin output line (at 7.62 0 180) (length 2.54) (name "~") (number "7")))
    (symbol "DUAL_3_1"
      (pin power_in line (at -2.54 -7.62 90) (length 3.81) (name "V-") (number "4"))
      (pin power_in line (at -2.54 7.62 270) (length 3.81) (name "V+") (number "8")))
    (symbol "DUAL_1_2" (pin input line (at 0 0 0) (length 2.54) (name "x") (number "99"))))
  (symbol "SINGLE" (property "Reference" "R" (at 0 0 0))
    (symbol "SINGLE_0_1" (rectangle (start -1 -2) (end 1 2)))
    (symbol "SINGLE_1_1" (pin passive line (at 0 3.81 270) (length 1.27) (name "~") (number "1")))))
)";
    const std::vector<SymbolDef> symbols = io::importKicadSymbols(text);
    REQUIRE(symbols.size() == 2);
    const SymbolDef& dual = symbols[0];
    CHECK(dual.units == 3);
    CHECK(dual.pins.size() == 8);  // the De Morgan drawing with its pin 99 is left out
    CHECK(symbolUnit(dual, 1).pins.size() == 3);
    CHECK(symbolUnit(dual, 3).pins.size() == 2);
    CHECK(symbolUnit(dual, 3).graphics.empty());
    // A part of one unit is as before.
    CHECK(symbols[1].units == 1);
    CHECK(symbols[1].pins[0].unit == 0);
    CHECK(symbols[1].graphics[0].unit == 0);

    Schematic schematic;
    for (int unit = 1; unit <= 3; ++unit) {
        SchSymbol part = makeSchSymbol(schematic, dual, unit);
        part.reference = "U1";
        part.position = {fromMm(50.8 * unit), fromMm(50.8)};
        schematic.symbols.push_back(part);
    }
    CHECK(referenceText(schematic.symbols[0]) == "U1A");
    CHECK(referenceText(schematic.symbols[2]) == "U1C");
    CHECK(schematic.symbols[1].symbol.pins.size() == 3);
    // The same reference three times is right here ...
    const auto duplicates = [](const Schematic& s) {
        int count = 0;
        for (const SchProblem& problem : findSchematicNets(s).problems) count += problem.type == "duplicate_reference";
        return count;
    };
    CHECK(duplicates(schematic) == 0);
    // ... and one component for the board, with the pins of all its units.
    schematic.labels.push_back({"OUT", pinPosition(schematic.symbols[0], schematic.symbols[0].symbol.pins[0])});
    schematic.labels.push_back({"OUT", pinPosition(schematic.symbols[1], schematic.symbols[1].symbol.pins[1])});
    const io::Netlist netlist = io::schematicNetlist(schematic);
    CHECK(netlist.components.size() == 1);
    bool joined = false;
    for (const io::NetlistNet& net : netlist.nets) {
        joined = joined || (net.name == "OUT" && net.pins.size() == 2 && net.pins[0].first == "U1" && net.pins[1].first == "U1");
    }
    CHECK(joined);
    // The same unit twice is a mistake.
    Schematic twice = schematic;
    twice.symbols.push_back(twice.symbols[0]);
    CHECK(duplicates(twice) == 1);

    // Numbering keeps the units of a part together, and fills a part before it begins the next.
    CHECK(annotateSchematic(schematic, true).empty());
    for (SchSymbol& part : schematic.symbols) part.reference = "U?";
    SchSymbol extra = makeSchSymbol(schematic, dual, 1);
    extra.reference = "U?";
    schematic.symbols.push_back(extra);
    annotateSchematic(schematic, false);
    CHECK(schematic.symbols[0].reference == "U1");
    CHECK(schematic.symbols[1].reference == "U1");
    CHECK(schematic.symbols[2].reference == "U1");
    CHECK(schematic.symbols[3].reference == "U2");  // a second unit A begins a new part

    // Kept in the file, and drawn with its letter.
    Board board;
    board.schematic = schematic;
    const Board back = io::readBoard(io::writeBoard(board));
    CHECK(back.schematic.symbols[1].unit == 2);
    CHECK(back.schematic.symbols[1].symbol.units == 3);
    CHECK(back.schematic.symbols[1].symbol.pins[0].unit == 2);
    CHECK(io::renderSchematicSvg(schematic).find(">U1B<") != std::string::npos);
}

TEST_CASE("A pin that must stay open is not reported as unconnected") {
    Schematic schematic;
    SymbolDef chip = makeBoxSymbol("CHIP", "U", {{"1", "IN", "left"}, {"2", "NC", "right"}});
    chip.pins[1].type = PinType::NoConnect;
    SchSymbol part = makeSchSymbol(schematic, chip);
    part.footprint = "X";
    schematic.symbols.push_back(part);
    int open = 0;
    std::string which;
    for (const SchProblem& problem : findSchematicNets(schematic).problems) {
        if (problem.type == "unconnected_pin") ++open, which = problem.message;
    }
    CHECK(open == 1);
    CHECK(which.find("U1.1") != std::string::npos);
}

TEST_CASE("A global net name is one net on every sheet, a plain one only on its own") {
    Schematic top;
    const SymbolDef r = builtinSymbols().at("R");
    const auto place = [&](Schematic& sheet, const std::string& reference, const std::string& net, bool global) {
        SchSymbol part = makeSchSymbol(sheet, r);
        part.reference = reference;
        part.footprint = "X";
        part.position = {fromMm(25.4), fromMm(25.4)};
        sheet.symbols.push_back(part);
        sheet.labels.push_back({net, pinPosition(part, part.symbol.pins[0]), global});
        sheet.labels.push_back({net + "_OTHER_" + reference, pinPosition(part, part.symbol.pins[1])});
    };
    place(top, "R1", "BUS", true);
    SchSheetBox box;
    box.name = "sub";
    const int index = top.addSheet(box);
    place(top.children[static_cast<std::size_t>(index)], "R2", "BUS", true);
    const auto together = [](const Schematic& schematic) {
        for (const SchNet& net : findSchematicNets(schematic).nets) {
            if (net.pins.size() == 2 && net.pins[0].first != net.pins[1].first) return net.name;
        }
        return std::string();
    };
    CHECK(together(top) == "BUS");
    // Without the mark the two names are two nets, one of them named after its sheet.
    top.labels[0].global = false;
    top.children[0].labels[0].global = false;
    CHECK(together(top).empty());
    // Kept in the file.
    top.labels[0].global = true;
    Board board;
    board.schematic = top;
    CHECK(io::readBoard(io::writeBoard(board)).schematic.labels[0].global);
    CHECK_FALSE(io::readBoard(io::writeBoard(board)).schematic.labels[1].global);
}

TEST_CASE("A drawing on a sheet has a colour of its own") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    SymbolGraphic line;
    line.a = {0, 0};
    line.b = {fromMm(10), 0};
    board.schematic.drawings.push_back(line);
    line.colour = "#1e90ff";
    line.filled = true;
    line.kind = SymbolGraphic::Kind::Rect;
    line.b = {fromMm(10), fromMm(5)};
    board.schematic.drawings.push_back(line);
    const std::string svg = io::renderSchematicSvg(board.schematic);
    CHECK(svg.find("stroke=\"#1e90ff\"") != std::string::npos);
    CHECK(svg.find("fill=\"#1e90ff\"") != std::string::npos);
    const Schematic read = io::readBoard(io::writeBoard(board)).schematic;
    REQUIRE(read.drawings.size() == 2);
    CHECK(read.drawings[0].colour.empty());
    CHECK(read.drawings[1].colour == "#1e90ff");
}

TEST_CASE("Net names: plain on the wire, global on a flag, hierarchical after a sign; they turn and are kept") {
    Schematic sheet;
    sheet.wires.push_back({{0, 0}, {fromMm(25.4), 0}});           // long enough for a name
    sheet.wires.push_back({{0, fromMm(10.16)}, {fromMm(2.54), fromMm(10.16)}});   // too short
    sheet.wires.push_back({{fromMm(50.8), 0}, {fromMm(50.8), fromMm(25.4)}});     // standing
    SchLabel plain{"SDA", {0, 0}};
    SchLabel shortWire{"SCL", {0, fromMm(10.16)}};
    SchLabel standing{"EN", {fromMm(50.8), fromMm(12.7)}};
    SchLabel global{"VBUS", {fromMm(25.4), 0}, true};
    global.shape = LabelShape::Input;
    sheet.labels = {plain, shortWire, standing, global};

    // On the end of a long wire a plain name is written along it; on a short one it goes off its end; on a
    // standing wire it stands; a flag always goes off the end.
    CHECK(labelDirection(sheet, sheet.labels[0]) == 0);
    CHECK(labelDirection(sheet, sheet.labels[1]) == 180);
    CHECK(labelDirection(sheet, sheet.labels[2]) == 90);
    CHECK(labelDirection(sheet, sheet.labels[3]) == 0);
    // Its own direction wins.
    sheet.labels[0].rotation = 270;
    CHECK(labelDirection(sheet, sheet.labels[0]) == 270);
    sheet.labels[0].rotation = -1;

    // A plain name has no outline and stands above its wire.
    const LabelLayout written = labelLayout(sheet, sheet.labels[0], fromMm(1.4));
    CHECK(written.outline.empty());
    CHECK(written.textCentre.y > 0);
    CHECK(written.textWidth > fromMm(2));
    CHECK(written.low.x >= 0);
    // An input flag points at its place; an output has a square end there and the point at the far end.
    LabelLayout flag = labelLayout(sheet, sheet.labels[3], fromMm(1.4));
    REQUIRE(!flag.outline.empty());
    CHECK(flag.outline.front() == sheet.labels[3].at);
    CHECK(flag.low.x == sheet.labels[3].at.x);
    CHECK(flag.high.x - flag.low.x > flag.textWidth);
    // The letters stand in the middle of the flag, and it is higher than they are.
    CHECK(flag.textCentre.y == sheet.labels[3].at.y);
    CHECK(flag.low.y + flag.high.y == 2 * sheet.labels[3].at.y);
    CHECK(flag.capital > 0);
    CHECK(flag.capital < fromMm(1.4));
    CHECK(flag.high.y - flag.low.y > flag.capital);
    sheet.labels[3].shape = LabelShape::Output;
    flag = labelLayout(sheet, sheet.labels[3], fromMm(1.4));
    CHECK(flag.outline.front().x == sheet.labels[3].at.x);
    CHECK(flag.outline.front().y != sheet.labels[3].at.y);
    // A standing name is written upwards.
    CHECK(labelLayout(sheet, sheet.labels[2], fromMm(1.4)).upright);
    // A hierarchical name has its sign at its place.
    SchLabel hier{"OUT", {fromMm(60.96), 0}};
    hier.hierarchical = true;
    const LabelLayout sign = labelLayout(sheet, hier, fromMm(1.4));
    CHECK(sign.outline.size() == 4);

    // The shapes by name, as in files and over MCP; KiCad's "unspecified" is passive.
    for (LabelShape shape : {LabelShape::Input, LabelShape::Output, LabelShape::Bidirectional, LabelShape::TriState, LabelShape::Passive}) {
        LabelShape back = LabelShape::Input;
        CHECK(labelShapeNamed(labelShapeName(shape), back));
        CHECK(back == shape);
    }
    LabelShape unspecified = LabelShape::Input;
    CHECK(labelShapeNamed("unspecified", unspecified));
    CHECK(unspecified == LabelShape::Passive);
    CHECK_FALSE(labelShapeNamed("sideways", unspecified));

    // Kept in the file with everything.
    sheet.labels.push_back(hier);
    sheet.labels.back().shape = LabelShape::TriState;
    sheet.labels.back().rotation = 180;
    Board board;
    board.schematic = sheet;
    const Schematic read = io::readBoard(io::writeBoard(board)).schematic;
    REQUIRE(read.labels.size() == sheet.labels.size());
    for (std::size_t i = 0; i < read.labels.size(); ++i) CHECK(read.labels[i] == sheet.labels[i]);

    // A hierarchical name on the top sheet leads nowhere: the check says so.
    const SchConnectivity checked = findSchematicNets(sheet);
    CHECK(std::any_of(checked.problems.begin(), checked.problems.end(), [](const SchProblem& p) { return p.type == "hierarchical_label_unconnected"; }));

    // The picture draws each the way of its kind: the plain name without a flag, the global one on a polygon.
    const std::string svg = io::renderSchematicSvg(sheet, io::drawingStyle("ctrleda"));
    CHECK(svg.find(">SDA</title>") != std::string::npos);
    CHECK(svg.find(">VBUS</title>") != std::string::npos);
}

TEST_CASE("A sheet box gets pins for the hierarchical names inside, each with its shape") {
    Schematic top;
    SchSheetBox box;
    box.name = "power";
    box.position = {0, 0};
    box.width = 8 * kSchematicGrid;
    box.height = 3 * kSchematicGrid;   // room for two pins on a side
    box.pins.push_back({"EN", {0, 2 * kSchematicGrid}});
    top.boxes.push_back(box);
    Schematic inside;
    const auto hier = [&](const std::string& name, LabelShape shape) {
        SchLabel label{name, {0, 0}};
        label.hierarchical = true;
        label.shape = shape;
        inside.labels.push_back(label);
    };
    hier("EN", LabelShape::Input);
    hier("VOUT", LabelShape::Output);
    hier("A", LabelShape::Bidirectional);
    hier("B", LabelShape::Passive);
    hier("C", LabelShape::TriState);
    inside.labels.push_back({"PLAIN", {0, 0}});   // a plain name makes no pin
    top.children.push_back(inside);

    CHECK(syncSheetPins(top, 0) == 4);
    const SchSheetBox& done = top.boxes[0];
    REQUIRE(done.pins.size() == 5);
    CHECK(done.pins[0].shape == LabelShape::Input);   // the pin that was there takes the shape of its name
    for (const SheetPin& pin : done.pins) {
        const bool right = pin.at.x == done.position.x + done.width;
        CHECK((right || pin.at.x == done.position.x));
        CHECK(right == (pin.shape == LabelShape::Output));
        CHECK(pin.at.y > done.position.y);
        CHECK(pin.at.y < done.position.y + done.height);
        for (const SheetPin& other : done.pins) CHECK((&other == &pin || !(other.at == pin.at)));
    }
    CHECK(done.height > 3 * kSchematicGrid);   // grown for four pins on the left
    CHECK(syncSheetPins(top, 0) == 0);          // nothing more to add
    CHECK(syncSheetPins(top, 5) == -1);

    // The sign of an input pin points into the box; the name is written inside.
    const SheetPin& en = done.pins[0];
    CHECK(sheetPinDirection(done, en) == 0);
    const LabelLayout layout = labelLayout(top, sheetPinLabel(done, en), fromMm(1.4));
    CHECK(layout.textCentre.x > done.position.x);
    REQUIRE(!layout.outline.empty());
    CHECK_FALSE(layout.outline.front() == en.at);   // no point at the edge: it points inwards

    // Kept in the file.
    Board board;
    board.schematic = top;
    const Schematic read = io::readBoard(io::writeBoard(board)).schematic;
    REQUIRE(read.boxes.size() == 1);
    CHECK(read.boxes[0].pins == done.pins);
    // The nets go through: the name inside and the pin are one net, so nothing is reported for them.
    const SchConnectivity nets = findSchematicNets(top);
    CHECK(std::none_of(nets.problems.begin(), nets.problems.end(), [](const SchProblem& p) { return p.type == "hierarchical_label_unconnected"; }));
}

namespace {
// The head of a PNG file: enough to know its size and its dots per inch.
std::string pngHead(unsigned width, unsigned height, unsigned pixelsPerMetre) {
    const auto big = [](unsigned v) { return std::string{static_cast<char>(v >> 24), static_cast<char>(v >> 16), static_cast<char>(v >> 8), static_cast<char>(v)}; };
    std::string png = "\x89PNG\r\n\x1a\n";
    png += big(13) + "IHDR" + big(width) + big(height) + std::string("\x08\x02\x00\x00\x00", 5) + big(0);
    if (pixelsPerMetre) png += big(9) + "pHYs" + big(pixelsPerMetre) + big(pixelsPerMetre) + std::string("\x01", 1) + big(0);
    png += big(0) + "IEND" + big(0);
    return png;
}
}  // namespace

TEST_CASE("Pictures and tables on a sheet: their size, the file, the picture of the sheet") {
    // 600 x 200 pixels at 300 dpi are 50.8 x 16.93 mm; without dpi 300 is taken; twice the scale is twice as big.
    const std::string png = pngHead(600, 200, 11811);
    int w = 0, h = 0;
    double dpi = 0;
    REQUIRE(imagePixels(png, w, h, dpi));
    CHECK(w == 600);
    CHECK(h == 200);
    CHECK(std::abs(dpi - 300) < 0.1);
    SchImage image = makeImage(png, {fromMm(10), fromMm(20)});
    CHECK(std::abs(toMm(image.width) - 50.8) < 0.01);
    CHECK(std::abs(makeImage(pngHead(600, 200, 0), {}).width - image.width) < fromMm(0.01));
    CHECK(std::abs(toMm(makeImage(png, {}, 2).width) - 101.6) < 0.01);
    // A JPEG with its density in the JFIF head (96 dpi) and its size in the frame.
    const std::string jpeg = std::string("\xFF\xD8\xFF\xE0\x00\x10JFIF\x00\x01\x01\x01\x00\x60\x00\x60\x00\x00", 20) +
                             std::string("\xFF\xC0\x00\x0B\x08\x00\x30\x00\x60\x01\x01\x11\x00", 13) + std::string("\xFF\xD9", 2);
    CHECK(imageFormat(jpeg) == "jpeg");
    REQUIRE(imagePixels(jpeg, w, h, dpi));
    CHECK(w == 96);
    CHECK(h == 48);
    CHECK(dpi == 96);
    CHECK(std::abs(toMm(makeImage(jpeg, {}).width) - 25.4) < 0.01);
    CHECK(makeImage("not a picture", {}).data.empty());
    // Base64 there and back, every length.
    for (std::size_t n = 0; n < 7; ++n) CHECK(fromBase64(toBase64(png.substr(0, n))) == png.substr(0, n));
    CHECK(toBase64("Man") == "TWFu");
    CHECK(fromBase64("TWE=") == "Ma");

    SchTable table;
    table.at = {fromMm(100), fromMm(80)};
    table.resize(2, 3);
    table.cells[0] = {"Rev", "Date", "What"};
    table.cells[1] = {"A", "2026-12-12", "First"};
    CHECK(table.width() == 3 * fromMm(20));
    CHECK(table.height() == 2 * fromMm(5.08));
    table.resize(3, 2);   // a row more, a column less; what was there stays
    CHECK(table.cells[1][1] == "2026-12-12");
    CHECK(table.cells[2][0].empty());
    table.resize(2, 3);
    table.cells[0][2] = "What";

    Schematic sheet;
    sheet.images.push_back(image);
    sheet.tables.push_back(table);
    CHECK_FALSE(sheet.empty());
    Board board;
    board.schematic = sheet;
    const Schematic read = io::readBoard(io::writeBoard(board)).schematic;
    REQUIRE(read.images.size() == 1);
    CHECK(read.images[0] == image);
    REQUIRE(read.tables.size() == 1);
    CHECK(read.tables[0] == table);
    const std::string svg = io::renderSchematicSvg(sheet, io::drawingStyle("ctrleda"));
    CHECK(svg.find("<image ") != std::string::npos);
    CHECK(svg.find("data:image/png;base64,") != std::string::npos);
    CHECK(svg.find(">2026-12-12</title>") != std::string::npos);
}

TEST_CASE("The name and the number of one pin are moved on their own and turn with the part") {
    SymbolDef chip;
    chip.name = "CHIP";
    chip.prefix = "U";
    chip.graphics.push_back({SymbolGraphic::Kind::Rect, {fromMm(-5.08), fromMm(-5.08)}, {fromMm(5.08), fromMm(5.08)}});
    chip.pins = {{"1", "VCCX", {fromMm(-7.62), fromMm(2.54)}, 0, fromMm(2.54)}, {"2", "GNDY", {fromMm(-7.62), fromMm(-2.54)}, 0, fromMm(2.54)}};
    Schematic sheet;
    SchSymbol part;
    part.symbol = chip;
    part.reference = "U1";
    sheet.symbols.push_back(part);
    // Where a text is written in the picture: the x and y of the <text> that holds it (before the strokes).
    const auto place = [](const std::string& svg, const std::string& words) {
        const std::size_t end = svg.find(">" + words + "</title>");
        REQUIRE(end != std::string::npos);
        const std::size_t start = svg.rfind("<path", end);
        return svg.substr(start, end - start);
    };
    io::DrawingStyle style = io::drawingStyle("ctrleda");
    const std::string before = io::renderSchematicSvg(sheet, style);
    sheet.symbols[0].symbol.pins[0].nameShift = {fromMm(2.54), 0};
    sheet.symbols[0].symbol.pins[0].numberShift = {0, fromMm(1.27)};
    const std::string after = io::renderSchematicSvg(sheet, style);
    CHECK(place(before, "VCCX") != place(after, "VCCX"));    // that name moved
    CHECK(place(before, "GNDY") == place(after, "GNDY"));    // the other did not
    CHECK(place(before, "1") != place(after, "1"));
    // Kept in the file.
    Board board;
    board.schematic = sheet;
    const SymbolPin read = io::readBoard(io::writeBoard(board)).schematic.symbols[0].symbol.pins[0];
    CHECK(read.nameShift == Point{fromMm(2.54), 0});
    CHECK(read.numberShift == Point{0, fromMm(1.27)});
}

TEST_CASE("The schematic is simulated with ngspice: the deck, the results read back") {
    // The divider of the netlist test: 5 V over 4k7 and 1M.
    Schematic schematic;
    schematic.symbols = {part("R", "V1", -10.16, 0), part("R", "R1", 0, 0), part("R", "R2", 10.16, 0), part("GND", "#PWR1", 20.32, -7.62)};
    schematic.symbols[0].fields["spice_model"] = "DC 5 AC 1";
    schematic.symbols[1].value = "4k7";
    schematic.symbols[2].value = "1M";
    schematic.labels = {{"IN", at(-10.16, 3.81)}, {"IN", at(0, 3.81)}, {"OUT", at(0, -3.81)}, {"OUT", at(10.16, 3.81)}};
    schematic.wires = {{at(-10.16, -3.81), at(-10.16, -7.62)}, {at(-10.16, -7.62), at(20.32, -7.62)}, {at(10.16, -3.81), at(10.16, -7.62)}};
    CHECK(io::spiceNodes(schematic) == std::vector<std::string>{"IN", "OUT"});
    CHECK(io::spiceNode("GND") == "0");
    CHECK(io::spiceNode("+3V3 rail") == "+3V3_rail");

    io::SimAnalysis tran;
    tran.kind = io::SimAnalysis::Kind::Tran;
    tran.step = 1e-6;
    tran.stop = 1e-3;
    const std::string deck = io::simulationDeck(schematic, tran, {"OUT", "i(V1)"}, "/tmp/r.raw", "divider");
    CHECK(deck.find("tran 1e-06 0.001\n") != std::string::npos);
    CHECK(deck.find("write /tmp/r.raw v(OUT) i(V1)\n") != std::string::npos);
    CHECK(deck.find(".endc\n.end\n") != std::string::npos);
    io::SimAnalysis dc;
    dc.kind = io::SimAnalysis::Kind::Dc;
    dc.source = "V1";
    dc.start = 0;
    dc.stop = 5;
    dc.step = 1;
    CHECK(io::simulationDeck(schematic, dc, {}, "r.raw").find("dc V1 0 5 1\n") != std::string::npos);
    CHECK(io::simulationDeck(schematic, dc, {}, "r.raw").find("write r.raw all\n") != std::string::npos);

    // An ASCII raw file as ngspice writes it, complex values too.
    const io::SimResult ac = io::parseSpiceRaw(
        "Title: * x\nDate: now\nPlotname: AC Analysis\nFlags: complex\nNo. Variables: 2\nNo. Points: 2\nVariables:\n"
        "\t0\tfrequency\tfrequency\n\t1\tv(out)\tvoltage\nValues:\n 0\t1.0e+01,0.0e+00\n\t9.9e-01,-6.2e-03\n\n 1\t1.0e+02,0.0e+00\n\t5.0e-01,-5.0e-01\n");
    CHECK(ac.error.empty());
    CHECK(ac.complex);
    CHECK(ac.plot == "AC Analysis");
    CHECK(ac.names == std::vector<std::string>{"frequency", "v(out)"});
    REQUIRE(ac.points() == 2);
    CHECK(ac.real[0][1] == 100);
    CHECK(ac.imag[1][1] == -0.5);
    CHECK_FALSE(io::parseSpiceRaw("nothing").error.empty());

    // With ngspice at hand the divider is really worked out: OUT = 5 * 1M / (1M + 4k7).
    if (io::findNgspice().empty()) return;
    io::SimAnalysis op;
    const io::SimResult rest = io::runSimulation(schematic, op, {"IN", "OUT"});
    INFO(rest.error + "\n" + rest.log);
    REQUIRE(rest.error.empty());
    const auto column = [](const io::SimResult& result, const std::string& name) {
        const auto found = std::find(result.names.begin(), result.names.end(), name);
        REQUIRE(found != result.names.end());
        return static_cast<std::size_t>(found - result.names.begin());
    };
    CHECK(std::abs(rest.real[column(rest, "v(out)")][0] - 5.0 * 1e6 / (1e6 + 4700)) < 1e-6);
    const io::SimResult swept = io::runSimulation(schematic, dc, {"OUT"});
    REQUIRE(swept.error.empty());
    CHECK(swept.points() == 6);
    CHECK(std::abs(swept.real[column(swept, "v(out)")].back() - 5.0 * 1e6 / (1e6 + 4700)) < 1e-6);
    io::SimAnalysis broken = dc;
    broken.source = "VNONE";
    CHECK_FALSE(io::runSimulation(schematic, broken, {"OUT"}).error.empty());
}

TEST_CASE("Commands hidden in the parts of a project do not reach the simulator") {
    const std::filesystem::path mark = std::filesystem::temp_directory_path() / "ctrleda-simulator-mark";
    std::filesystem::remove(mark);
    const std::string commands = ".CONTROL\nshell touch " + mark.string() + "\n.endc";
    Schematic schematic;
    schematic.symbols = {part("R", "V1", 0, 0), part("R", "R1", 10.16, 0), part("GND", "#PWR1", 0, -7.62)};
    schematic.symbols[0].fields["spice_model"] = "DC 5\n" + commands;
    schematic.symbols[1].fields["spice_lib"] = "* model\n  " + commands + "\n*# shell touch " + mark.string() + "\n.param x=1";
    schematic.symbols[1].value = "1k";
    schematic.wires = {{at(0, 3.81), at(10.16, 3.81)}, {at(0, -3.81), at(0, -7.62)}, {at(10.16, -3.81), at(10.16, -7.62)}, {at(10.16, -7.62), at(0, -7.62)}};
    const std::string deck = io::simulationDeck(schematic, {}, {}, "result.raw", "title\n" + commands);
    CHECK(deck.find("shell") == std::string::npos);
    CHECK(deck.find(".param x=1") != std::string::npos);
    CHECK(deck.find(".control") == deck.rfind(".control"));
    CHECK(deck.find("write result.raw") != std::string::npos);
    if (!io::findNgspice().empty()) {
        const io::SimResult result = io::runSimulation(schematic, {}, {});
        INFO(result.error + "\n" + result.log);
        CHECK(result.error.empty());
    }
    CHECK_FALSE(std::filesystem::exists(mark));
}

TEST_CASE("A part brings its own SPICE model, written for PSpice") {
    // The 1M of the divider as a subcircuit of a maker (EPC writes its models so): its text in the field
    // spice_lib goes into the netlist once however many parts have it, and ngspice reads it in PSpice mode.
    Schematic schematic;
    schematic.symbols = {part("R", "V1", -10.16, 0), part("R", "R1", 0, 0), part("R", "U1", 10.16, 0), part("GND", "#PWR1", 20.32, -7.62),
                         part("R", "U2", 30.48, 0)};
    schematic.symbols[0].fields["spice_model"] = "DC 5";
    schematic.symbols[1].value = "4k7";
    const std::string model = ".subckt LOAD a b\n.param rload=1Meg\nGload a b Value {v(a,b)/(rload*(1+0*(Temp-25)))}\n.ends LOAD";
    for (int i : {2, 4}) {
        schematic.symbols[i].fields["spice_model"] = "LOAD";
        schematic.symbols[i].fields["spice_lib"] = model;
        schematic.symbols[i].fields["spice_dialect"] = "pspice";
    }
    // The two loads side by side: 500k.
    schematic.labels = {{"IN", at(-10.16, 3.81)}, {"IN", at(0, 3.81)}, {"OUT", at(0, -3.81)}, {"OUT", at(10.16, 3.81)}, {"OUT", at(30.48, 3.81)}};
    schematic.wires = {{at(-10.16, -3.81), at(-10.16, -7.62)}, {at(-10.16, -7.62), at(20.32, -7.62)}, {at(10.16, -3.81), at(10.16, -7.62)},
                       {at(30.48, -3.81), at(30.48, -7.62)}, {at(30.48, -7.62), at(20.32, -7.62)}};
    const std::string netlist = io::spiceNetlist(schematic, "load");
    CHECK(netlist.find(".subckt LOAD a b") != std::string::npos);
    CHECK(netlist.find(".subckt LOAD a b") == netlist.rfind(".subckt LOAD a b"));
    CHECK(netlist.find("XU1 OUT 0 LOAD") != std::string::npos);
    if (io::findNgspice().empty()) return;
    io::SimAnalysis op;
    const io::SimResult rest = io::runSimulation(schematic, op, {"OUT"});
    INFO(rest.error + "\n" + rest.log);
    REQUIRE(rest.error.empty());
    const auto found = std::find(rest.names.begin(), rest.names.end(), "v(out)");
    REQUIRE(found != rest.names.end());
    CHECK(std::abs(rest.real[static_cast<std::size_t>(found - rest.names.begin())][0] - 5.0 * 5e5 / (5e5 + 4700)) < 1e-6);
}

namespace {
// A part of pins with these names, numbered from 1, each at its own place on the sheet.
SchSymbol pinned(const std::string& reference, double x, const std::vector<std::string>& names) {
    SchSymbol symbol;
    symbol.reference = reference;
    symbol.position = at(x, 0);
    for (std::size_t i = 0; i < names.size(); ++i) {
        SymbolPin pin;
        pin.number = std::to_string(i + 1);
        pin.name = names[i];
        pin.at = {0, fromMm(2.54 * static_cast<double>(i))};
        symbol.symbol.pins.push_back(pin);
    }
    return symbol;
}
// Net names on the pins of a part, in the order of its pins.
void nameNets(Schematic& schematic, const SchSymbol& symbol, const std::vector<std::string>& nets) {
    for (std::size_t i = 0; i < nets.size(); ++i) schematic.labels.push_back({nets[i], pinPosition(symbol, symbol.symbol.pins[i])});
}
}  // namespace

TEST_CASE("The nets of a schematic are told sheet by sheet: which wires, names and pins of a sheet are of a net") {
    Schematic top;
    top.symbols = {part("R", "R1", 0, 0), part("R", "R2", 25.4, 0), part("GND", "#PWR1", 50.8, 0)};
    const auto pinAt = [](const SchSymbol& symbol, int pin) { return pinPosition(symbol, symbol.symbol.pins[static_cast<std::size_t>(pin)]); };
    top.wires.push_back({pinAt(top.symbols[0], 0), pinAt(top.symbols[1], 0)});
    top.labels = {{"SIG", pinAt(top.symbols[0], 0)}, {"GND", pinAt(top.symbols[1], 1)}};
    Schematic below;
    below.symbols = {part("R", "R3", 0, 0), part("R", "R4", 25.4, 0)};
    below.wires.push_back({pinAt(below.symbols[0], 0), pinAt(below.symbols[1], 0)});
    SchSheetBox box;
    box.name = "sub";
    box.position = at(76.2, 0);
    top.boxes = {box};
    top.children = {below};
    const auto find = [](const std::vector<SchNetOnSheet>& nets, const std::string& reference, const std::string& pin) {
        for (const SchNetOnSheet& net : nets) {
            if (std::find(net.pins.begin(), net.pins.end(), std::pair{reference, pin}) != net.pins.end()) return net;
        }
        return SchNetOnSheet{};
    };
    const std::vector<SchNetOnSheet> first = netsOnSheet(top, {}), second = netsOnSheet(top, {0});
    const SchNetOnSheet signal = find(first, "R1", "1");
    CHECK(signal.name == "SIG");
    CHECK(signal.wires == std::vector<int>{0});
    CHECK(signal.labels == std::vector<int>{0});
    CHECK(signal.symbolPins.size() == 2);
    // The power symbol belongs to its net although it is no pin of it.
    const SchNetOnSheet ground = find(first, "R2", "2");
    CHECK(std::find(ground.symbolPins.begin(), ground.symbolPins.end(), std::pair{2, 0}) != ground.symbolPins.end());
    // On the sheet below: its own net with its own wire, and nothing of the net of the top sheet.
    CHECK(find(second, "R3", "1").wires == std::vector<int>{0});
    CHECK(find(second, "R3", "1").symbolPins.size() == 2);
    CHECK(find(second, "R1", "1").wires.empty());
    CHECK(find(second, "R1", "1").symbolPins.empty());
    CHECK(find(first, "R3", "1").wires.empty());
    CHECK(netsOnSheet(top, {5}).empty());
}

TEST_CASE("Runs of a simulation: a part swept through values, Monte Carlo, put together on one sweep") {
    // A sweep: linear, by decades, and what cannot be.
    const std::vector<io::SimRun> linear = io::parameterSweep("R1", 1000, 3000, 1000);
    REQUIRE(linear.size() == 3);
    CHECK(linear[0].label == "R1=1000");
    CHECK(linear[2].values.at("R1") == "3000");
    const std::vector<io::SimRun> decades = io::parameterSweep("C1", 1e-9, 1e-6, 0, 1);
    REQUIRE(decades.size() == 4);
    CHECK(decades[3].values.at("C1") == "1e-06");
    CHECK_THROWS(io::parameterSweep("R1", 1, 10, -1));
    CHECK_THROWS(io::parameterSweep("R1", 0, 1e6, 1));   // a million runs
    CHECK_THROWS(io::parameterSweep("", 1, 2, 1));
    // A part given another value, on a sheet below too.
    Schematic schematic;
    schematic.symbols = {part("R", "R1", 0, 0), part("C", "C1", 10, 0), part("R", "V1", 20, 0)};
    schematic.symbols[0].value = "10k";
    schematic.symbols[1].value = "100n";
    schematic.symbols[1].fields["tolerance"] = "10%";
    schematic.symbols[2].fields["spice_model"] = "DC 5";
    Schematic below;
    below.symbols = {part("R", "R7", 0, 0)};
    below.symbols[0].value = "1k";
    schematic.boxes.push_back({"sub"});
    schematic.children.push_back(below);
    const Schematic changed = io::withValues(schematic, {{"R1", "4.7k"}, {"R7", "2k"}, {"V1", "3"}});
    CHECK(changed.symbols[0].value == "4.7k");
    CHECK(changed.children[0].symbols[0].value == "2k");
    CHECK(changed.symbols[2].fields.at("spice_model") == "DC 5");   // a source by text stays
    // Monte Carlo: the first run nominal, the others within the tolerance of each part, the same for the same seed.
    const std::vector<io::SimRun> runs = io::monteCarlo(schematic, 20, 0.01, 42);
    REQUIRE(runs.size() == 20);
    CHECK(runs[0].label == "nominal");
    CHECK(std::stod(runs[0].values.at("R1")) == 10000);
    bool differs = false;
    for (const io::SimRun& run : runs) {
        const double r = std::stod(run.values.at("R1")), c = std::stod(run.values.at("C1"));
        CHECK(std::abs(r - 10000) <= 100.0001);       // 1 %: the default
        CHECK(std::abs(c - 100e-9) <= 10e-9 + 1e-15);  // 10 %: its own
        differs = differs || r != 10000;
        CHECK(run.values.count("V1") == 0);           // a source does not vary
    }
    CHECK(differs);
    const std::vector<io::SimRun> again = io::monteCarlo(schematic, 20, 0.01, 42);
    for (std::size_t i = 0; i < runs.size(); ++i) CHECK(runs[i].values == again[i].values);
    CHECK(io::monteCarlo(schematic, 20, 0.01, 43)[5].values != runs[5].values);
    for (const io::SimRun& run : io::monteCarlo(schematic, 30, 0.01, 7, true)) CHECK(std::abs(std::stod(run.values.at("R1")) - 10000) <= 100.0001);
    CHECK_THROWS(io::monteCarlo(schematic, 0, 0.01, 1));
    // Two runs on sweeps of their own: the second taken onto the first in a straight line.
    io::SimResult one, two;
    one.plot = two.plot = "Transient Analysis";
    one.names = two.names = {"time", "v(out)"};
    one.real = {{0, 1, 2}, {0, 10, 20}};
    one.imag = {{0, 0, 0}, {0, 0, 0}};
    two.real = {{0, 0.5, 2}, {0, 1, 4}};
    two.imag = {{0, 0, 0}, {0, 0, 0}};
    const io::SimResult merged = io::mergeRuns({one, two}, {"a", "b"});
    REQUIRE(merged.names == std::vector<std::string>{"time", "v(out) [a]", "v(out) [b]"});
    CHECK(std::abs(merged.real[2][1] - 2) < 1e-12);   // 1 + (4 - 1) / 3
    CHECK(std::abs(merged.real[2][2] - 4) < 1e-12);
}

TEST_CASE("Models of the library: a part takes one, the netlist carries it, and ngspice works it out") {
    // A diode: its own element, the pins by name in SPICE's order (anode, cathode).
    const io::SpiceLibraryModel* led = io::findSpiceModel("LED_RED");
    REQUIRE(led);
    CHECK(io::spiceLibrary().size() >= 20);
    CHECK_FALSE(io::findSpiceModel("NONE"));
    Schematic schematic;
    schematic.symbols = {part("R", "V1", -10.16, 0), part("R", "R1", 0, 0), part("D", "D1", 10.16, 0)};
    schematic.symbols[0].fields["spice_model"] = "DC 5";
    schematic.symbols[1].value = "150";
    io::useSpiceModel(schematic.symbols[2], *led);
    CHECK(schematic.symbols[2].fields.at("spice_model") == "LED_RED");
    CHECK(schematic.symbols[2].fields.at("spice_pins") == "2 1");   // builtin D: 1 = K, 2 = A
    CHECK(schematic.symbols[2].fields.count("spice_primitive") == 0);
    nameNets(schematic, schematic.symbols[0], {"IN", "GND"});
    nameNets(schematic, schematic.symbols[1], {"IN", "OUT"});
    nameNets(schematic, schematic.symbols[2], {"GND", "OUT"});
    // A MOSFET on a symbol numbered G S D, called Q2: a subcircuit, written XQ2 with its nodes as D G S.
    SchSymbol fet = pinned("Q2", 30, {"G", "S", "D"});
    io::useSpiceModel(fet, *io::findSpiceModel("2N7002"));
    CHECK(fet.fields.at("spice_primitive") == "X");
    CHECK(fet.fields.at("spice_pins") == "3 1 2");
    schematic.symbols.push_back(fet);
    nameNets(schematic, fet, {"IN", "GND", "DRAIN"});
    schematic.symbols.push_back(part("R", "R2", 40, 0));
    schematic.symbols.back().value = "10k";
    nameNets(schematic, schematic.symbols.back(), {"IN", "DRAIN"});
    // An op-amp as a follower of 2 V between 5 V and 0 V.
    SchSymbol amp = pinned("U1", 50, {"+", "-", "OUT", "V+", "V-"});
    io::useSpiceModel(amp, *io::findSpiceModel("OPAMP_IDEAL"));
    CHECK(amp.fields.count("spice_primitive") == 0);   // U is a subcircuit anyway
    schematic.symbols.push_back(amp);
    nameNets(schematic, amp, {"REF", "FOLLOW", "FOLLOW", "IN", "GND"});
    schematic.symbols.push_back(part("R", "V2", 60, 0));
    schematic.symbols.back().fields["spice_model"] = "DC 2";
    nameNets(schematic, schematic.symbols.back(), {"REF", "GND"});
    const std::string netlist = io::spiceNetlist(schematic, "models");
    INFO(netlist);
    CHECK(netlist.find("D1 OUT 0 LED_RED") != std::string::npos);
    CHECK(netlist.find("XQ2 DRAIN IN 0 2N7002") != std::string::npos);
    CHECK(netlist.find(".subckt 2N7002 D G S") != std::string::npos);
    CHECK(netlist.find("XU1 REF FOLLOW FOLLOW IN 0 OPAMP_IDEAL") != std::string::npos);
    if (io::findNgspice().empty()) return;
    io::SimAnalysis op;
    const io::SimResult rest = io::runSimulation(schematic, op, {"OUT", "DRAIN", "FOLLOW"});
    INFO(rest.error + "\n" + rest.log);
    REQUIRE(rest.error.empty());
    const auto value = [&](const std::string& name) {
        const auto found = std::find(rest.names.begin(), rest.names.end(), name);
        REQUIRE(found != rest.names.end());
        return rest.real[static_cast<std::size_t>(found - rest.names.begin())][0];
    };
    CHECK(value("v(out)") > 1.75);    // a red LED at about 20 mA
    CHECK(value("v(out)") < 2.05);
    CHECK(value("v(drain)") < 0.2);   // the MOSFET is on with 5 V on its gate
    CHECK(std::abs(value("v(follow)") - 2.0) < 1e-3);
    // A sweep of R1 with ngspice: the LED current, so its voltage, falls as R1 grows.
    const io::SimResult swept = io::runSimulations(schematic, op, {"OUT"}, io::parameterSweep("R1", 100, 1000, 450));
    INFO(swept.error);
    REQUIRE(swept.error.empty());
    const auto run = [&](const std::string& name) {
        const auto found = std::find(swept.names.begin(), swept.names.end(), name);
        REQUIRE(found != swept.names.end());
        return swept.real[static_cast<std::size_t>(found - swept.names.begin())][0];
    };
    CHECK(run("v(out) [R1=100]") > run("v(out) [R1=550]"));
    CHECK(run("v(out) [R1=550]") > run("v(out) [R1=1000]"));
    // Monte Carlo of a transient: one curve for each run on one time axis.
    io::SimAnalysis tran;
    tran.kind = io::SimAnalysis::Kind::Tran;
    tran.step = 1e-6;
    tran.stop = 1e-4;
    const io::SimResult spread = io::runSimulations(schematic, tran, {"OUT"}, io::monteCarlo(schematic, 3, 0.05, 1));
    REQUIRE(spread.error.empty());
    REQUIRE(spread.names.size() == 4);
    CHECK(spread.names[1] == "v(out) [nominal]");
    for (std::size_t v = 1; v < 4; ++v) CHECK(spread.real[v].size() == spread.real[0].size());
}

TEST_CASE("A symbol can write names inside its body, as a block diagram has them") {
    SymbolDef chip;
    chip.name = "DRIVER";
    chip.graphics.push_back({SymbolGraphic::Kind::Rect, {-5'080'000, 2'540'000}, {5'080'000, -2'540'000}});
    SymbolGraphic label;
    label.kind = SymbolGraphic::Kind::Text;
    label.a = {1'270'000, 0};
    label.radius = 1'000'000;
    label.text = "LDO & UVLO";
    chip.graphics.push_back(label);
    // It goes through the library file as it was.
    const std::vector<SymbolDef> read = io::readLibrarySymbols(io::writeLibrary({}, {chip}));
    REQUIRE(read.size() == 1);
    REQUIRE(read[0].graphics.size() == 2);
    const SymbolGraphic& back = read[0].graphics[1];
    REQUIRE(back.kind == SymbolGraphic::Kind::Text);
    REQUIRE(back.text == "LDO & UVLO");
    REQUIRE(back.a == Point{1'270'000, 0});
    REQUIRE(back.radius == 1'000'000);
    // The sheet writes it, upright even on a turned part, in the colour of the body's lines.
    Schematic schematic;
    SchSymbol placed;
    placed.symbol = read[0];
    placed.reference = "U1";
    placed.rotation = 90;
    schematic.symbols.push_back(placed);
    // In a font of the system, so that the text stays a <text> (osifont and KiCad's lettering become strokes).
    io::DrawingStyle style = io::drawingStyle();
    style.font = "DejaVu Sans";
    const std::string svg = io::renderSchematicSvg(schematic, style);
    const std::size_t at = svg.find(">LDO &amp; UVLO</text>");
    REQUIRE(at != std::string::npos);
    const std::size_t start = svg.rfind("<text", at);
    REQUIRE(svg.substr(start, at - start).find("rotate") == std::string::npos);
    REQUIRE(svg.substr(start, at - start).find("text-anchor=\"middle\"") != std::string::npos);
}

TEST_CASE("ngspice beside the program is found before any other") {
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path self = fs::read_symlink("/proc/self/exe", error);
    if (error) return;   // only where the program can tell its own place this way; the others are checked by hand
    const fs::path folder = self.parent_path() / "spice" / "bin";
    const bool there = fs::exists(folder);
    fs::create_directories(folder);
    const fs::path program = folder / "ngspice";
    { std::ofstream(program) << "#!/bin/sh\n"; }
    CHECK(ctrleda::io::findNgspice() == program.string());
    fs::remove(program);
    if (!there) fs::remove_all(self.parent_path() / "spice");
}

TEST_CASE("Ground is one bar and earth three, each naming its net") {
    const auto symbols = builtinSymbols();
    const SymbolDef& ground = symbols.at("GND");
    const SymbolDef& earth = symbols.at("EARTH");
    REQUIRE(ground.graphics.size() == 2);  // the pin's line and one bar
    REQUIRE(earth.graphics.size() == 4);   // the pin's line and three bars, each shorter
    REQUIRE(isGroundSymbol(ground));
    REQUIRE(isGroundSymbol(earth));
    REQUIRE_FALSE(isGroundSymbol(symbols.at("PWR")));
    Schematic sheet;
    REQUIRE(makeSchSymbol(sheet, ground).value == "GND");
    REQUIRE(makeSchSymbol(sheet, earth).value == "Earth");
    REQUIRE(makeSchSymbol(sheet, symbols.at("PWR")).value.empty());
}

TEST_CASE("Power symbols are drawn with the pen of the wires") {
    Schematic sheet;
    sheet.symbols.push_back(makeSchSymbol(sheet, builtinSymbols().at("GND")));
    io::DrawingStyle style = io::drawingStyle();
    style.wireWidth = 0.27;
    const std::string svg = io::renderSchematicSvg(sheet, style);
    REQUIRE(svg.find("stroke=\"" + style.power + "\" stroke-width=\"0.27\"") != std::string::npos);
}

TEST_CASE("A plain part whose symbol names no footprint has a usual one") {
    SymbolDef r = builtinSymbols().at("R");
    const auto library = basicFootprints();
    for (const auto& [name, usual] : std::map<std::string, std::string>{{"R", "R_0603"}, {"Device:R_Small_US", "R_0603"}, {"C", "C_0603"},
             {"D_Schottky", "D_0603"}, {"LED", "LED_0603"}, {"L_Small", "L_0603"}, {"C_Polarized", ""}, {"R_Potentiometer", ""}, {"Relay", ""}, {"", ""}}) {
        r.name = name;
        CAPTURE(name);
        REQUIRE(usualFootprint(r) == usual);
        REQUIRE((usual.empty() || library.count(usual) == 1));
    }
    r.name = "R";
    r.pins[0].number = "A";   // the pads of the chip are 1 and 2
    REQUIRE(usualFootprint(r).empty());
    REQUIRE(usualFootprint(builtinSymbols().at("GND")).empty());
}

TEST_CASE("A part named by no value takes the name of its symbol, and a part lying across is written over") {
    const auto symbols = builtinSymbols();
    Schematic sheet;
    SymbolDef unnamed = symbols.at("R");
    unnamed.value.clear();
    REQUIRE(makeSchSymbol(sheet, unnamed).value == "R");
    SchSymbol part = makeSchSymbol(sheet, symbols.at("C"));
    part.position = {fromMm(50.8), fromMm(50.8)};
    const SymbolTexts upright = symbolTexts(part);
    REQUIRE_FALSE(upright.centred);
    part.rotation = 90;
    const Point a = pinPosition(part, part.symbol.pins[0]), b = pinPosition(part, part.symbol.pins[1]);
    REQUIRE(a.y == b.y);  // the capacitor stands upright; turned, it lies across
    const SymbolTexts across = symbolTexts(part);
    REQUIRE(across.centred);
    // Both texts over the part, between its pins: not on a pin.
    REQUIRE(across.reference.y > std::max(a.y, part.position.y));
    REQUIRE(across.value.y > std::max(a.y, part.position.y));
    REQUIRE(across.reference.x > std::min(a.x, b.x));
    REQUIRE(across.reference.x < std::max(a.x, b.x));
}

TEST_CASE("The standard frame has numbers along the top and letters down the sides, as KiCad's sheet") {
    Schematic sheet;
    sheet.frame = builtinFrame("Standard");
    REQUIRE(sheet.frame.zones);
    const std::string svg = io::renderSchematicSvg(sheet);
    // Written in the stroke font: each letter carries its text as a title.
    for (const char* name : {"<title>1</title>", "<title>2</title>", "<title>A</title>", "<title>B</title>"}) REQUIRE(svg.find(name) != std::string::npos);
}

TEST_CASE("Pins off the grid are found and Align Items to Grid puts them on it with their wires") {
    Schematic sheet;
    SchSymbol part = makeSchSymbol(sheet, builtinSymbols().at("R"));
    part.position = {fromMm(50.8) + 300'000, fromMm(50.8) + 200'000};  // as from another program
    sheet.symbols.push_back(part);
    const Point pin = pinPosition(sheet.symbols[0], sheet.symbols[0].symbol.pins[0]);
    sheet.wires.push_back({pin, {pin.x, pin.y + fromMm(10)}});
    const std::vector<SchProblem> off = offGridPins(sheet);
    REQUIRE(off.size() == 2);
    REQUIRE(off[0].type == "off_grid");
    REQUIRE(alignToGrid(sheet) > 0);
    REQUIRE(offGridPins(sheet).empty());
    // The wire still ends on the pin.
    REQUIRE(sheet.wires[0].a == pinPosition(sheet.symbols[0], sheet.symbols[0].symbol.pins[0]));
    REQUIRE(alignToGrid(sheet) == 0);
}

TEST_CASE("U1 and u1 are one reference, as KiCad takes them") {
    Schematic sheet;
    SchSymbol a = makeSchSymbol(sheet, builtinSymbols().at("R"));
    a.reference = "R1";
    a.position = {fromMm(25.4), fromMm(25.4)};
    SchSymbol b = a;
    b.reference = "r1";
    b.position = {fromMm(50.8), fromMm(25.4)};
    sheet.symbols = {a, b};
    const auto problems = findSchematicNets(sheet).problems;
    REQUIRE(std::any_of(problems.begin(), problems.end(), [](const SchProblem& p) { return p.type == "duplicate_reference"; }));
}

TEST_CASE("Two wires ending on a pin get a junction dot, as in KiCad") {
    Schematic sheet;
    SchSymbol part = makeSchSymbol(sheet, builtinSymbols().at("R"));
    part.position = {fromMm(50.8), fromMm(50.8)};
    sheet.symbols.push_back(part);
    const Point pin = pinPosition(sheet.symbols[0], sheet.symbols[0].symbol.pins[0]);
    const auto dots = [&] {
        const std::string svg = io::renderSchematicSvg(sheet);
        const std::size_t group = svg.find("id=\"junctions\"");
        REQUIRE(group != std::string::npos);
        const std::size_t end = svg.find("</g>", group);
        std::size_t count = 0;
        for (std::size_t at = svg.find("<circle", group); at != std::string::npos && at < end; at = svg.find("<circle", at + 1)) ++count;
        return count;
    };
    sheet.wires.push_back({pin, {pin.x - fromMm(5.08), pin.y}});
    REQUIRE(dots() == 0);  // one wire on a pin: no dot
    sheet.wires.push_back({pin, {pin.x + fromMm(5.08), pin.y}});
    REQUIRE(dots() == 1);  // two wires and the pin
}

TEST_CASE("A net name where two wires cross is reported") {
    Schematic sheet;
    sheet.wires = {{{0, fromMm(10.16)}, {fromMm(20.32), fromMm(10.16)}}, {{fromMm(10.16), 0}, {fromMm(10.16), fromMm(20.32)}}};
    SchLabel label;
    label.net = "X";
    label.at = {fromMm(10.16), fromMm(10.16)};
    sheet.labels.push_back(label);
    const auto problems = findSchematicNets(sheet).problems;
    REQUIRE(std::any_of(problems.begin(), problems.end(), [](const SchProblem& p) { return p.type == "label_multiple_wires"; }));
}

TEST_CASE("Break Wire makes two wires meeting at the point") {
    Schematic sheet;
    sheet.wires = {{{0, 0}, {fromMm(10.16), 0}}};
    REQUIRE_FALSE(breakWire(sheet, {0, 0}));
    REQUIRE_FALSE(breakWire(sheet, {fromMm(5.08), fromMm(2.54)}));
    REQUIRE(breakWire(sheet, {fromMm(5.08), 0}));
    REQUIRE(sheet.wires.size() == 2);
    REQUIRE(sheet.wires[0].b == Point{fromMm(5.08), 0});
    REQUIRE(sheet.wires[1].a == Point{fromMm(5.08), 0});
    REQUIRE(sheet.wires[1].b == Point{fromMm(10.16), 0});
}

TEST_CASE("The next net name of a row goes up by one, as KiCad's increment") {
    REQUIRE(nextName("D7") == "D8");
    REQUIRE(nextName("D9") == "D10");
    REQUIRE(nextName("A9_N") == "A10_N");
    REQUIRE(nextName("CLK") == "CLK");
    REQUIRE(nextName("Č9ž") == "Č10ž");
    REQUIRE(nextName("") == "");
}

TEST_CASE("A global net name placed once is reported, as KiCad does") {
    Schematic sheet;
    sheet.wires = {{{0, 0}, {fromMm(10.16), 0}}};
    SchLabel label;
    label.net = "SDA";
    label.global = true;
    label.at = {0, 0};
    sheet.labels.push_back(label);
    const auto has = [](const Schematic& s, const char* type) {
        const auto problems = findSchematicNets(s).problems;
        return std::any_of(problems.begin(), problems.end(), [&](const SchProblem& p) { return p.type == type; });
    };
    REQUIRE(has(sheet, "global_label_single"));
    label.at = {fromMm(10.16), 0};
    sheet.labels.push_back(label);
    REQUIRE_FALSE(has(sheet, "global_label_single"));
}

TEST_CASE("A global net name says on which other sheets it is, as KiCad's intersheet references") {
    Schematic root;
    SchLabel sda;
    sda.net = "SDA";
    sda.global = true;
    sda.at = {fromMm(10.16), fromMm(10.16)};
    root.labels.push_back(sda);
    Schematic child;
    child.labels.push_back(sda);
    root.children.push_back(child);
    root.children.push_back(child);
    SchSheetBox box;
    box.name = "A";
    box.position = {fromMm(50.8), fromMm(50.8)};
    box.width = box.height = fromMm(20.32);
    root.boxes.push_back(box);
    box.name = "B";
    box.position = {fromMm(101.6), fromMm(50.8)};
    root.boxes.push_back(box);
    const auto sheets = globalNameSheets(root);
    REQUIRE(sheets.at("SDA") == std::vector<int>{1, 2, 3});
    const std::string svg = io::renderSchematicSvg(root, io::drawingStyle(), "", 1, 3, &sheets);
    REQUIRE(svg.find(">SDA [2,3]<") != std::string::npos);
    REQUIRE(io::renderSchematicSvg(root).find(">SDA<") != std::string::npos);
}

TEST_CASE("Parts are numbered from a chosen number, by sheet, or only those selected, as KiCad's Annotate") {
    Schematic root;
    const auto part = [](Schematic& sheet, const char* reference, double x) {
        SchSymbol r = makeSchSymbol(sheet, builtinSymbols().at("R"));
        r.reference = reference;
        r.position = {fromMm(x), fromMm(50.8)};
        sheet.symbols.push_back(r);
    };
    part(root, "R?", 25.4);
    part(root, "R?", 50.8);
    Schematic child;
    part(child, "R?", 25.4);
    root.children.push_back(child);
    SchSheetBox box;
    box.name = "power";
    root.boxes.push_back(box);

    Schematic a = root;
    AnnotateOptions start;
    start.start = 10;
    annotateSchematic(a, start);
    REQUIRE(a.symbols[0].reference == "R10");
    REQUIRE(a.symbols[1].reference == "R11");
    REQUIRE(a.children[0].symbols[0].reference == "R12");

    Schematic b = root;
    AnnotateOptions bySheet;
    bySheet.perSheet = true;
    annotateSchematic(b, bySheet);
    REQUIRE(b.symbols[0].reference == "R101");
    REQUIRE(b.symbols[1].reference == "R102");
    REQUIRE(b.children[0].symbols[0].reference == "R201");

    // Only the selected one gets a number anew; the others keep theirs, and their numbers are taken.
    Schematic c = root;
    c.symbols[0].reference = "R1";
    c.symbols[1].reference = "R2";
    c.children[0].symbols[0].reference = "R2";
    AnnotateOptions only;
    only.all = true;
    only.only = {&c.children[0].symbols[0]};
    annotateSchematic(c, only);
    REQUIRE(c.symbols[0].reference == "R1");
    REQUIRE(c.symbols[1].reference == "R2");
    REQUIRE(c.children[0].symbols[0].reference == "R3");
}

TEST_CASE("A sheet box turns with its pins and a picture turns about its middle, as in KiCad") {
    SchSheetBox box;
    box.position = {fromMm(25.4), fromMm(25.4)};
    box.width = 8 * kSchematicGrid;
    box.height = 4 * kSchematicGrid;
    box.pins = {{"IN", {box.position.x, box.position.y + 2 * kSchematicGrid}, LabelShape::Input},          // on the left edge
                {"OUT", {box.position.x + 8 * kSchematicGrid, box.position.y + kSchematicGrid}, LabelShape::Output}};  // on the right
    const SchSheetBox before = box;
    turnSheetBox(box);
    REQUIRE(box.width == before.height);
    REQUIRE(box.height == before.width);
    // The left edge became the bottom edge, the right edge the top; all on the grid.
    REQUIRE(box.pins[0].at.y == box.position.y);
    REQUIRE(box.pins[1].at.y == box.position.y + box.height);
    for (const SheetPin& pin : box.pins) {
        REQUIRE(pin.at.x % kSchematicGrid == 0);
        REQUIRE(pin.at.y % kSchematicGrid == 0);
    }
    for (int i = 0; i < 3; ++i) turnSheetBox(box);
    REQUIRE(box == before);  // four turns: as it was

    SchImage image;
    image.at = {0, 0};
    image.width = fromMm(20);
    image.height = fromMm(10);
    image.data = pngHead(200, 100, 0);
    turnImage(image);
    REQUIRE(image.rotation == 90);
    REQUIRE(image.width == fromMm(10));
    REQUIRE(image.at == Point{fromMm(5), fromMm(-5)});
    // Kept in the file; drawn turned in the picture of the sheet.
    Board saved;
    saved.schematic.images.push_back(image);
    const Board loaded = io::readBoard(io::writeBoard(saved));
    REQUIRE(loaded.schematic.images.size() == 1);
    REQUIRE(loaded.schematic.images[0].rotation == 90);
    REQUIRE(io::renderSchematicSvg(loaded.schematic).find("transform=\"rotate(-90 ") != std::string::npos);
}

TEST_CASE("A table turns about its middle, as KiCad turns tables") {
    SchTable table;
    table.at = {fromMm(10), fromMm(50)};
    table.resize(2, 2);   // 40 mm wide, 10.16 mm high
    const auto before = table.room();
    table.turn();
    REQUIRE(table.rotation == 90);
    const auto after = table.room();
    REQUIRE(after.second.x - after.first.x == before.second.y - before.first.y);   // its sides swap
    REQUIRE(after.first.x + after.second.x == before.first.x + before.second.x);   // its middle stays
    Board saved;
    saved.schematic.tables.push_back(table);
    const Board loaded = io::readBoard(io::writeBoard(saved));
    REQUIRE(loaded.schematic.tables[0].rotation == 90);
    REQUIRE(io::renderSchematicSvg(loaded.schematic).find("class=\"table\" font-size=\"1.27\" transform=\"rotate(-90 ") != std::string::npos);
    for (int i = 0; i < 3; ++i) table.turn();
    REQUIRE(table.rotation == 0);
}

TEST_CASE("Cells of a table are joined and line up their text to the left, the middle or the right") {
    Schematic sheet;
    SchTable table;
    table.at = {fromMm(10), fromMm(100)};
    table.resize(3, 3);
    table.columns = {fromMm(20), fromMm(20), fromMm(20)};
    table.cells = {{"Title over three", "", ""}, {"A", "Middle", "Right"}, {"x", "y", "z"}};
    table.align = {"c", "lcr"};
    REQUIRE(table.merge(0, 0, 1, 3));
    CHECK(table.mergeAt(0, 2) == &table.merged[0]);
    CHECK(table.hidden(0, 1));
    CHECK(!table.hidden(0, 0));
    CHECK(!table.hidden(1, 1));
    CHECK(table.alignOf(0, 0) == 'c');
    CHECK(table.alignOf(1, 2) == 'r');
    CHECK(table.alignOf(2, 2) == 'l');
    CHECK(!table.merge(2, 2, 2, 1));   // out of the table
    // A join over another replaces it; 1 x 1 splits.
    REQUIRE(table.merge(1, 1, 2, 2));
    CHECK(table.merged.size() == 2);
    REQUIRE(table.merge(1, 1, 1, 1));
    CHECK(table.merged.size() == 1);
    // Made smaller, a join is cut to the table.
    SchTable smaller = table;
    smaller.resize(3, 2);
    REQUIRE(smaller.merged.size() == 1);
    CHECK(smaller.merged[0].columns == 2);
    smaller.resize(3, 1);
    CHECK(smaller.merged.empty());
    sheet.tables.push_back(table);

    // The picture: the title in the middle of the three cells, no line between them; the second row as asked.
    // Letters are drawn as strokes: the room of the strokes of a text tells where it stands.
    const std::string svg = io::renderSchematicSvg(sheet, io::drawingStyle("ctrleda"));
    const auto spread = [&](const std::string& words) {
        const std::size_t title = svg.find("<title>" + words + "</title>");
        REQUIRE(title != std::string::npos);
        const std::size_t d = svg.rfind(" d=\"", title) + 4;
        const std::string path = svg.substr(d, svg.find('"', d) - d);
        double low = 1e9, high = -1e9;
        for (std::size_t i = 0; i < path.size();) {
            if (path[i] == 'M' || path[i] == 'L') {
                char* end = nullptr;
                const double x = std::strtod(path.c_str() + i + 1, &end);
                low = std::min(low, x), high = std::max(high, x);
                i = static_cast<std::size_t>(end - path.c_str());
            } else {
                ++i;
            }
        }
        return std::pair{low, high};
    };
    // The table's left edge in the picture.
    const std::size_t box = svg.find("<rect", svg.find("class=\"table\""));
    const std::size_t xAt = svg.find(" x=\"", box) + 4;
    const double left = std::strtod(svg.c_str() + xAt, nullptr);
    const auto [titleLow, titleHigh] = spread("Title over three");
    CHECK(std::abs((titleLow + titleHigh) / 2 - (left + 30)) < 0.3);   // the middle of the three cells
    const auto [rightLow, rightHigh] = spread("Right");
    CHECK(std::abs(rightHigh - (left + 60 - 0.635)) < 0.3);            // to the right of the third cell
    const auto [middleLow, middleHigh] = spread("Middle");
    CHECK(std::abs((middleLow + middleHigh) / 2 - (left + 30)) < 0.3);
    const auto [aLow, aHigh] = spread("A");
    CHECK(std::abs(aLow - (left + 0.635)) < 0.3);
    // No upright line through the first row between its cells; the others have theirs.
    int uprights = 0;
    for (std::size_t at = svg.find("<line", box); at != std::string::npos && at < svg.find("</g>", box); at = svg.find("<line", at + 1)) {
        const std::string line = svg.substr(at, svg.find("/>", at) - at);
        const auto value = [&](const char* name) { return std::strtod(line.c_str() + line.find(name) + std::strlen(name) + 2, nullptr); };
        if (std::abs(value("x1") - value("x2")) < 1e-6) ++uprights;
    }
    CHECK(uprights == 2 * 2);   // two lines between columns, in the two rows that are not joined
    // Kept in the file.
    Board board;
    board.schematic = sheet;
    const Board again = io::readBoard(io::writeBoard(board));
    REQUIRE(again.schematic.tables.size() == 1);
    CHECK(again.schematic.tables[0].merged == table.merged);
    CHECK(again.schematic.tables[0].alignOf(1, 1) == 'c');
    CHECK(again.schematic.tables[0].alignOf(0, 0) == 'c');
}

TEST_CASE("Lines of a sheet: a wire with a width of its own is kept, drawn and joined by it", "[schematic][lines]") {
    using Stroke = SymbolGraphic::Stroke;
    Board board;
    Schematic& sheet = board.schematic;
    sheet.wires = {{at(0, 0), at(10, 0)}, {at(10, 0), at(20, 0), false, {fromMm(0.6), "#cc0000", Stroke::Dashed}}, {at(0, 10), at(20, 10), true, {fromMm(1.5), {}, Stroke::Default}}};
    SymbolDef box;
    box.name = "BOX";
    box.graphics = {{SymbolGraphic::Kind::Rect, at(-5, -5), at(5, 5)}};
    box.graphics[0].width = fromMm(0.5);
    SchSymbol placed = makeSchSymbol(sheet, box);
    placed.position = at(40, 20);
    sheet.symbols.push_back(placed);

    SECTION("saved and read again") {
        const Board read = ctrleda::io::readBoard(ctrleda::io::writeBoard(board));
        CHECK(read.schematic.wires == sheet.wires);
        REQUIRE(read.schematic.symbols.size() == 1);
        CHECK(read.schematic.symbols[0].symbol.graphics[0].width == fromMm(0.5));
    }
    SECTION("drawn") {
        ctrleda::io::DrawingStyle style;
        style.pinWidth = 0.123;
        const std::string svg = ctrleda::io::renderSchematicSvg(sheet, style);
        CHECK(svg.find("stroke-width=\"0.6\" stroke=\"#cc0000\" stroke-dasharray=") != std::string::npos);
        CHECK(svg.find("stroke-width=\"1.5\"") != std::string::npos);
        CHECK(svg.find("stroke-width=\"0.5\"") != std::string::npos);
    }
    SECTION("joined only with its like, unless they lie on each other") {
        CHECK_FALSE(tidyWires(sheet));
        CHECK(sheet.wires.size() == 3);
        sheet.wires[0].b = at(12, 0);
        CHECK(tidyWires(sheet));
        REQUIRE(sheet.wires.size() == 2);
        CHECK(sheet.wires[0].a == at(0, 0));
        CHECK(sheet.wires[0].b == at(20, 0));
        CHECK(sheet.wires[0].line.width == fromMm(0.6));
    }
    SECTION("many pieces of one line become one") {
        sheet.wires.clear();
        for (int i = 99; i >= 0; --i) sheet.wires.push_back({at(i * 2, 0), at(i * 2 + 2, 0)});
        for (int i = 0; i < 50; ++i) sheet.wires.push_back({at(i * 4, 5), at(i * 4 + 2, 5)});
        CHECK(tidyWires(sheet));
        CHECK(sheet.wires.size() == 51);
    }
    SECTION("cut in two, both keep it") {
        CHECK(breakWire(sheet, at(15, 0)));
        CHECK(std::count_if(sheet.wires.begin(), sheet.wires.end(), [](const SchWire& w) { return w.line.width == fromMm(0.6); }) == 2);
    }
}

TEST_CASE("A note of several lines is written line under line", "[schematic][lines]") {
    Schematic sheet;
    sheet.texts.push_back({"first\nsecond\n\nfourth\n", {fromMm(10), fromMm(50)}, fromMm(2)});
    CHECK(linesOf(sheet.texts[0].text) == std::vector<std::string>{"first", "second", "", "fourth"});
    const auto [low, high] = noteRoom(sheet.texts[0]);
    CHECK(low.y < fromMm(50 - 3 * 1.2 * 2));
    CHECK(high.x - low.x < fromMm(12));
    const std::string svg = ctrleda::io::renderSchematicSvg(sheet, {});
    CHECK(svg.find("first\nsecond") == std::string::npos);
}

TEST_CASE("Lines and notes of a KiCad sheet come over as they were drawn", "[schematic][lines]") {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ctrleda-kicad-lines";
    fs::remove_all(folder);
    fs::create_directories(folder);
    std::ofstream(folder / "t.kicad_sch") << R"X((kicad_sch (version 20231120) (generator "eeschema") (uuid "root") (paper "A4")
      (lib_symbols (symbol "x:BOX" (symbol "BOX_1_1"
        (rectangle (start -5 5) (end 5 -5) (stroke (width 0.254) (type default)) (fill (type none)))
        (polyline (pts (xy 0 0) (xy 2 0)) (stroke (width 0.6) (type dash)) (fill (type none))))))
      (wire (pts (xy 10 10) (xy 20 10)) (stroke (width 0) (type default)))
      (wire (pts (xy 10 20) (xy 20 20)) (stroke (width 0.5) (type dot) (color 255 0 0 1)))
      (rectangle (start 30 30) (end 60 50) (stroke (width 0) (type default)) (fill (type none)))
      (polyline (pts (xy 1 1) (xy 9 1)) (stroke (width 0.3) (type dash)))
      (text "one\ntwo" (at 100 100 0) (effects (font (size 2 2)) (justify left bottom)))
      (text "middle" (at 100 120 0) (effects (font (size 2 2))))
      (text_box "words that do not fit into one line" (at 100 130 0) (size 20 20) (effects (font (size 2 2)) (justify left top)))))X";
    const Schematic sheet = ctrleda::io::importKicadSchematic((folder / "t.kicad_sch").string());
    using Stroke = SymbolGraphic::Stroke;
    REQUIRE(sheet.wires.size() == 2);
    CHECK_FALSE(sheet.wires[0].line.own());
    CHECK(sheet.wires[1].line == SchLine{fromMm(0.5), "#ff0000", Stroke::Dotted});
    REQUIRE(sheet.drawings.size() == 3);
    CHECK(sheet.drawings[0].stroke == Stroke::Solid);
    CHECK(sheet.drawings[1].stroke == Stroke::Dashed);
    CHECK(sheet.drawings[1].width == fromMm(0.3));
    REQUIRE(sheet.texts.size() == 3);
    CHECK(linesOf(sheet.texts[0].text).size() == 2);
    CHECK(sheet.texts[1].at.x < sheet.texts[0].at.x);                  // centred on its place
    CHECK(sheet.texts[0].at.y - sheet.texts[1].at.y > fromMm(20));     // two lines stand on the place, not hang from it
    CHECK(linesOf(sheet.texts[2].text).size() >= 2);
    const auto [low, high] = noteRoom(sheet.texts[2]);
    CHECK(high.x - low.x <= fromMm(20));
}

TEST_CASE("The fields and the notes of a KiCad part keep their size, their turn and their place") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "ctrleda-fields";
    std::filesystem::create_directories(folder);
    const std::filesystem::path file = folder / "fields.kicad_sch";
    // A capacitor whose value is written small and upwards, one turned by 90 degrees whose value is so level, a title in
    // bold slanted letters and a ground whose pin is not shown.
    io::writeTextFile(file.string(), R"((kicad_sch (version 20230121) (generator eeschema) (paper "A4")
      (lib_symbols
        (symbol "Device:C" (pin_numbers hide) (pin_names hide)
          (property "Reference" "C" (at 0 0 0)) (property "Value" "C" (at 0 0 0))
          (symbol "C_1_1" (polyline (pts (xy -2 0.5) (xy 2 0.5))) (polyline (pts (xy -2 -0.5) (xy 2 -0.5)))
            (text "MIX" (at 0 0 0) (effects (font (size 1.016 1.016))))
            (pin passive line (at 0 3.81 270) (length 3) (name "~") (number "1"))
            (pin passive line (at 0 -3.81 90) (length 3) (name "~") (number "2"))))
        (symbol "power:GND" (power) (pin_names (offset 0))
          (property "Reference" "#PWR" (at 0 0 0)) (property "Value" "GND" (at 0 0 0))
          (symbol "GND_0_1" (polyline (pts (xy 0 0) (xy 0 -1.27) (xy 1.27 -1.27))))
          (symbol "GND_1_1" (pin power_in line (at 0 0 270) (length 0) hide (name "GND") (number "1")))))
      (symbol (lib_id "Device:C") (at 50 50 0) (unit 1)
        (property "Reference" "C1" (at 53 50 0) (effects (font (size 1.27 1.27)) (justify left)))
        (property "Value" "22uF" (at 55 60 90) (effects (font (size 0.9 0.9)) (justify left))))
      (symbol (lib_id "Device:C") (at 80 50 90) (unit 1)
        (property "Reference" "C2" (at 80 45 90) (effects (font (size 1.27 1.27))))
        (property "Value" "10uF" (at 80 56 90) (effects (font (size 1.27 1.27)))))
      (symbol (lib_id "power:GND") (at 50 53.81 0) (unit 1)
        (property "Reference" "#PWR1" (at 50 60 0) (effects (font (size 1.27 1.27)) hide))
        (property "Value" "GND" (at 50 57 0) (effects (font (size 1.27 1.27)))))
      (text "Power" (at 20 20 0) (effects (font (size 5 5) (thickness 1) bold italic) (justify left bottom)))
    ))");
    const Schematic sheet = io::importKicadSchematic(file.string());
    REQUIRE(sheet.symbols.size() == 3);
    const SchSymbol &first = sheet.symbols[0], &second = sheet.symbols[1];
    CHECK_FALSE(first.referenceUpright);
    CHECK(first.referenceSize == 0);
    CHECK(first.valueUpright);
    CHECK(first.valueSize == fromMm(1.2));
    // Left justified and upwards: it begins at its place and goes up from there.
    const SymbolTexts places = symbolTexts(first);
    CHECK(std::abs(places.value.y - fromMm(-60)) < fromMm(0.05));
    CHECK(std::abs(places.value.x - fromMm(55)) < fromMm(0.6));
    CHECK(std::abs(places.reference.x - fromMm(53)) < fromMm(0.05));
    // Turned with the part, the texts lie level again, around their places.
    CHECK_FALSE(second.valueUpright);
    const SymbolTexts lying = symbolTexts(second);
    CHECK(lying.centred);
    CHECK(std::abs(lying.value.x - fromMm(80)) < fromMm(0.05));
    CHECK(lying.value.y < fromMm(-56));
    REQUIRE(first.symbol.graphics.size() == 3);
    CHECK(first.symbol.graphics[2].text == "MIX");
    REQUIRE(sheet.texts.size() == 1);
    CHECK(sheet.texts[0].bold);
    CHECK(sheet.texts[0].italic);
    CHECK(std::abs(sheet.texts[0].size - fromMm(6.6667)) < fromMm(0.01));
    // And all of it comes back from the file of ctrlEDA.
    Board board;
    board.schematic = sheet;
    const Schematic again = io::readBoard(io::writeBoard(board)).schematic;
    CHECK(again.symbols[0].valueSize == first.valueSize);
    CHECK(again.symbols[0].valueUpright);
    CHECK(again.texts[0].bold);
    CHECK(again.texts[0].italic);
    std::filesystem::remove_all(folder);
}

TEST_CASE("A wired part that is turned or mirrored keeps its connections, and its texts go round with it") {
    // R1 stands between +5V above and GND below; both wires run in one line through its place.
    Schematic sheet;
    SchSymbol r = makeSchSymbol(sheet, builtinSymbols().at("R"));
    r.reference = "R1";
    r.valueShift = {fromMm(-6), fromMm(4)};
    r.valueSize = fromMm(1.2);
    r.value = "10k";
    sheet.symbols.push_back(r);
    const Point up = pinPosition(r, r.symbol.pins[0]), down = pinPosition(r, r.symbol.pins[1]);
    REQUIRE(up.x == down.x);
    const Point top{up.x, up.y + fromMm(12.7)}, bottom{down.x, down.y - fromMm(12.7)};
    sheet.wires = {{up, top}, {down, bottom}};
    sheet.labels.push_back({"+5V", top});
    sheet.labels.push_back({"GND", bottom});
    const auto netOf = [&](const char* pin) {
        for (const SchNet& net : findSchematicNets(sheet).nets) {
            for (const auto& [reference, number] : net.pins) {
                if (reference == "R1" && number == pin) return net.name;
            }
        }
        return std::string();
    };
    const std::string first = netOf("1"), second = netOf("2");
    REQUIRE(first != second);
    const SymbolTexts was = symbolTexts(sheet.symbols[0]);
    for (int turn = 1; turn <= 8; ++turn) {
        SchSymbol& part = sheet.symbols[0];
        std::vector<Point> before;
        for (const SymbolPin& pin : part.symbol.pins) before.push_back(pinPosition(part, pin));
        turnPart(part, turn == 5 || turn == 7);
        followTurnedPins(sheet, 0, before);
        tidyWires(sheet);
        CAPTURE(turn);
        CHECK(netOf("1") == first);
        CHECK(netOf("2") == second);
        if (turn == 1) CHECK(part.valueUpright);
        if (turn == 4) {
            // Once round: everything where it was.
            CHECK(std::abs(symbolTexts(part).value.x - was.value.x) < 10);
            CHECK(std::abs(symbolTexts(part).value.y - was.value.y) < 10);
            CHECK_FALSE(part.valueUpright);
        }
    }
}

TEST_CASE("The wires of a turned chip are drawn anew round everything else") {
    // Four pins to the left and four to the right, wired straight to two rows of names; pins 2 and 3 are joined by the
    // wire that goes on from them.
    Schematic sheet;
    SchSymbol chip;
    chip.symbol.name = "CHIP";
    chip.reference = "U1";
    const Coord g = kSchematicGrid;
    chip.symbol.graphics.push_back(SymbolGraphic{SymbolGraphic::Kind::Rect, {-2 * g, -3 * g}, {2 * g, 3 * g}});
    for (int i = 0; i < 8; ++i) {
        SymbolPin pin;
        pin.number = pin.name = std::to_string(i + 1);
        const bool left = i < 4;
        pin.at = {(left ? -3 : 3) * g, (left ? 2 - i : i - 6) * g};
        pin.angle = left ? 0 : 180;
        chip.symbol.pins.push_back(pin);
    }
    chip.position = {20 * g, 20 * g};
    sheet.symbols.push_back(chip);
    for (int i = 0; i < 8; ++i) {
        const Point pin = pinPosition(chip, chip.symbol.pins[static_cast<std::size_t>(i)]);
        const Point end{pin.x + (i < 4 ? -8 : 8) * g, pin.y};
        sheet.wires.push_back({pin, end});
        if (i != 2) sheet.labels.push_back({"N" + std::to_string(i + 1), end});
        if (i == 2) sheet.wires.push_back({end, {end.x, end.y + g}});
    }
    const auto nets = [&] {
        std::map<std::string, std::string> net;
        for (const SchNet& one : findSchematicNets(sheet).nets) {
            for (const auto& [reference, number] : one.pins) net[number] = one.name;
        }
        return net;
    };
    const auto was = nets();
    REQUIRE(was.size() == 8);
    REQUIRE(was.at("2") == was.at("3"));
    for (int turn = 1; turn <= 6; ++turn) {
        SchSymbol& part = sheet.symbols[0];
        std::vector<Point> before;
        for (const SymbolPin& pin : part.symbol.pins) before.push_back(pinPosition(part, pin));
        turnPart(part, turn == 5);
        followTurnedPins(sheet, 0, before);
        tidyWires(sheet);
        CAPTURE(turn);
        CHECK(nets() == was);
        // No wire of its own runs through the body.
        for (const SchWire& wire : sheet.wires) {
            CHECK((wire.a.x == wire.b.x || wire.a.y == wire.b.y));
            const Point middle{(wire.a.x + wire.b.x) / 2, (wire.a.y + wire.b.y) / 2};
            CHECK_FALSE((std::abs(middle.x - part.position.x) < g && std::abs(middle.y - part.position.y) < g));
        }
    }
}

TEST_CASE("Moving, resizing or turning never joins two wires that only came to lie over each other") {
    // Two sheet boxes side by side, joined by RX and TX on lines one step apart, as in STMBL 5.0.
    const Coord g = kSchematicGrid;
    Schematic sheet;
    SchSheetBox left, right;
    left.name = "ctrl", right.name = "hv";
    left.position = {0, 0}, right.position = {20 * g, 0};
    left.width = right.width = 8 * g;
    left.height = right.height = 6 * g;
    left.pins = {{"RX", {8 * g, 3 * g}}, {"TX", {8 * g, 2 * g}}};
    right.pins = {{"RX", {20 * g, 3 * g}}, {"TX", {20 * g, 2 * g}}};
    sheet.boxes = {left, right};
    sheet.wires = {{left.pins[0].at, right.pins[0].at}, {left.pins[1].at, right.pins[1].at}};
    const Schematic was = sheet;
    // Which pins of the right box a pin of the left one is joined to, going along the wires.
    const auto reached = [&](Point from) {
        std::vector<Point> open{from};
        std::set<std::pair<Coord, Coord>> seen;
        const auto touches = [](Point p, const SchWire& w) {
            return p.x >= std::min(w.a.x, w.b.x) && p.x <= std::max(w.a.x, w.b.x) && p.y >= std::min(w.a.y, w.b.y) && p.y <= std::max(w.a.y, w.b.y);
        };
        while (!open.empty()) {
            const Point p = open.back();
            open.pop_back();
            if (!seen.insert({p.x, p.y}).second) continue;
            for (const SchWire& w : sheet.wires) {
                if (touches(p, w)) open.push_back(w.a), open.push_back(w.b);
                for (Point end : {w.a, w.b}) {
                    for (const SchWire& other : sheet.wires) {
                        if (seen.count({other.a.x, other.a.y}) && touches(end, other)) open.push_back(end);
                    }
                }
            }
        }
        std::string found;
        for (const SheetPin& pin : sheet.boxes[1].pins) {
            if (seen.count({pin.at.x, pin.at.y})) found += pin.name + " ";
        }
        return found;
    };
    const auto check = [&] {
        CHECK(reached(sheet.boxes[0].pins[0].at) == "RX ");
        CHECK(reached(sheet.boxes[0].pins[1].at) == "TX ");
        for (const SchWire& w : sheet.wires) CHECK((w.a.x == w.b.x || w.a.y == w.b.y));
    };
    check();
    SECTION("moved") {
        const Point by{-5 * g, -9 * g};
        const auto go = [&](Point p) { return Point{p.x + by.x, p.y + by.y}; };
        std::vector<Point> moved, fixed;
        for (SheetPin& pin : sheet.boxes[0].pins) moved.push_back(pin.at), pin.at = go(pin.at);
        for (const SheetPin& pin : sheet.boxes[1].pins) fixed.push_back(pin.at);
        sheet.boxes[0].position = go(sheet.boxes[0].position);
        sheet.wires = stretchWires(was.wires, {}, moved, fixed, by);
        CHECK(keepJoined(sheet, was, {}, {0}, {}, go));
        tidyWires(sheet);
        check();
        // Joined as it was: nothing to do.
        CHECK_FALSE(keepJoined(sheet, was, {}, {0}, {}, go));
    }
    SECTION("the pins of one edge taken elsewhere") {
        sheet.boxes[0].pins[0].at = {3 * g, 6 * g};
        sheet.boxes[0].pins[1].at = {4 * g, 6 * g};
        CHECK(keepJoined(sheet, was, 0));
        tidyWires(sheet);
        check();
    }
}

TEST_CASE("Tidying wires never parts a joint where four of them meet") {
    // A cross of four wires, each with an end in the middle; and one going through with two ends on it.
    for (const bool through : {false, true}) {
        Schematic sheet;
        const Point middle{0, 0}, left{-fromMm(12.7), 0}, right{fromMm(12.7), 0}, up{0, fromMm(12.7)}, down{0, -fromMm(12.7)};
        if (through) sheet.wires = {{left, middle}, {middle, right}, {up, down}};
        else sheet.wires = {{left, middle}, {up, middle}, {middle, right}, {middle, down}};
        int n = 0;
        for (Point end : {left, right, up, down}) {
            SchSymbol part = makeSchSymbol(sheet, builtinSymbols().at("R"));
            part.reference = "R" + std::to_string(++n);
            const Point pin = pinPosition(part, part.symbol.pins[0]);
            part.position = {part.position.x + end.x - pin.x, part.position.y + end.y - pin.y};
            // Its other end stands clear of the wires.
            if (end == up) part.rotation = 0;
            sheet.symbols.push_back(part);
        }
        const auto joined = [&] {
            std::size_t most = 0;
            for (const SchNet& net : findSchematicNets(sheet).nets) most = std::max(most, net.pins.size());
            return most;
        };
        const std::size_t before = joined();
        CAPTURE(through);
        REQUIRE(before >= 4);
        tidyWires(sheet);
        CHECK(joined() == before);
        tidyWires(sheet);
        CHECK(joined() == before);
        // Two wires in one line with nothing across are one, as before.
        Schematic plain;
        plain.wires = {{left, middle}, {middle, right}};
        tidyWires(plain);
        CHECK(plain.wires.size() == 1);
    }
}

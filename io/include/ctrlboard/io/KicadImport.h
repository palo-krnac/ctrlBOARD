#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::io {

// Reads one KiCad footprint (the text of a .kicad_mod file) into a ctrlBOARD
// library footprint. This is a one-way import: ctrlBOARD keeps its libraries
// in its own format. Pads come over with their type, shape, size, drill and
// layer side; drawings (silkscreen, courtyard) are not imported yet.
// Throws std::runtime_error when the text is not a footprint.
core::Footprint importKicadFootprint(const std::string& text);

// The 3D model a KiCad footprint names: the file (as written in the
// footprint, usually with a variable such as ${KICAD8_3DMODEL_DIR} in
// front) and how the model sits on the footprint. `file` is empty when the
// footprint names none.
struct KicadModel {
    std::string file;
    double offset[3] = {0, 0, 0};  // mm
    double rotate[3] = {0, 0, 0};  // degrees
    double scale[3] = {1, 1, 1};
};
KicadModel kicadFootprintModel(const std::string& text);

// Reads the symbols of a KiCad symbol library (the text of a .kicad_sym
// file) into ctrlBOARD symbols. One-way, like the footprints. Pins, lines,
// rectangles, circles and arcs (as short lines) come over; texts do not.
// The units of a part with several units are drawn together as one symbol.
// Throws std::runtime_error when the text is not a symbol library.
std::vector<core::SymbolDef> importKicadSymbols(const std::string& text);
// The symbols of a KiCad 8+ library kept as a folder (.kicad_symdir), one file per symbol: the texts of its
// files read as one library, so that a symbol may extend one in another file.
std::vector<core::SymbolDef> importKicadSymbolFolder(const std::vector<std::string>& texts);

// What a schematic says about the board: the parts and how their pins are joined.
struct NetlistComponent {
    std::string reference;
    std::string value;
    std::string footprint;  // name in the library, without KiCad's "Library:" prefix
    bool doNotPlace = false;
    std::map<std::string, std::string> fields;  // lower-case names: mpn, manufacturer, ...
};

struct NetlistNet {
    std::string name;
    std::vector<std::pair<std::string, std::string>> pins;  // reference, pad name
};

struct Netlist {
    std::vector<NetlistComponent> components;
    std::vector<NetlistNet> nets;
};

// Reads a netlist exported from the KiCad schematic editor (a .net file).
// Throws std::runtime_error when the text is not a netlist.
Netlist readKicadNetlist(const std::string& text);

struct NetlistReport {
    std::vector<std::string> added;      // parts placed, parked below the board
    std::vector<std::string> updated;    // parts that were on the board already
    std::vector<std::string> missing;    // "R1: footprint R_0603 is not in the library"
    std::vector<std::string> unknownPins;  // "U1.33": the footprint has no such pad
    std::vector<std::string> notInNetlist;  // parts on the board the netlist does not have
    std::vector<std::string> replaced;   // "R1: R_0603 -> R_0402": parts that got another footprint, in the same place
    int copper = 0;                      // tracks and vias that went with their pads to another net
    int nets = 0;
};

// The netlist of the board's own schematic. Power symbols are not parts.
Netlist schematicNetlist(const core::Schematic& schematic);

// What was changed on the board goes back into its schematic: the value, the footprint, the fields
// (part number, manufacturer...) and "do not place" of a part,
// and a reference that was changed on the board when the part can be told for sure (the only part of
// the schematic that is not on the board, with the same value and footprint). Each line of the report
// says what was changed. Nothing is added to the schematic or taken from it.
struct SchematicUpdateReport {
    std::vector<std::string> values;      // "R1: value 10k -> 22k"
    std::vector<std::string> footprints;  // "R1: footprint R_0603 -> R_0402"
    std::vector<std::string> references;  // "R7 -> R12"
    std::vector<std::string> fields;      // "R1: mpn -> RC0402FR-0710KL", "R1: not placed"
    std::vector<std::string> unknown;     // parts of the board the schematic does not have
    int changes() const { return static_cast<int>(values.size() + footprints.size() + references.size() + fields.size()); }
};
// `library` tells what a footprint brought along itself; that is not taken for a change of the part.
SchematicUpdateReport updateSchematicFromBoard(core::Board& board, const std::map<std::string, core::Footprint>& library = {});

// Brings the board in line with the netlist. New parts are placed from the
// library in a row below the board, ready to be moved into place. Parts that
// are on the board keep their position; their value, fields and nets are
// updated, and a part with another footprint in the netlist gets it in the same place. Tracks, vias and pours
// follow their pads when a net is called otherwise. Nothing is removed.
NetlistReport applyNetlist(core::Board& board, const Netlist& netlist,
                           const std::map<std::string, core::Footprint>& library);

// What an import of a KiCad project brought over, and what it left behind.
struct KicadProjectReport {
    int sheets = 0, symbols = 0, wires = 0, labels = 0;
    int footprints = 0, tracks = 0, vias = 0, zones = 0;
    std::vector<std::string> notes;  // things that were not taken over, in words
};

// Reads the schematic of a KiCad project (a .kicad_sch file of KiCad 6 and later, or a .sch of KiCad 5 and
// before with the symbols of the project's cache library) with the sheets
// below it. One-way, like the libraries. Parts come with their symbols as the schematic holds
// them, their units, values, footprints and fields; wires, buses, net names, marks for open
// pins, texts, the sheets in sheets with their pins, the paper and the title block.
// A global label stays a global net name: the same net on every sheet.
// Throws std::runtime_error when a file cannot be read or is not a schematic.
core::Schematic importKicadSchematic(const std::string& path, KicadProjectReport* report = nullptr);

// Reads a KiCad board (the text of a .kicad_pcb file) into `board`: the outline, the copper
// layers, the footprints as they are placed with their pads and nets, tracks, vias, zones
// (filled anew) and areas kept free of copper. The board is moved so that its lower left
// corner is the origin. Throws std::runtime_error when the text is not a board.
void importKicadBoard(const std::string& text, core::Board& board, KicadProjectReport* report = nullptr);

// A whole KiCad project: `path` is its .kicad_pro, .kicad_sch or .kicad_pcb; the schematic and
// the board of the same name next to it are read, whichever are there.
core::Board importKicadProject(const std::string& path, KicadProjectReport* report = nullptr);

}  // namespace ctrlboard::io

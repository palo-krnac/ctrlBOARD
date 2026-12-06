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
    int nets = 0;
};

// The netlist of the board's own schematic. Power symbols are not parts.
Netlist schematicNetlist(const core::Schematic& schematic);

// Brings the board in line with the netlist. New parts are placed from the
// library in a row below the board, ready to be moved into place. Parts that
// are on the board keep their position; their value, fields and nets are
// updated. Nothing is removed.
NetlistReport applyNetlist(core::Board& board, const Netlist& netlist,
                           const std::map<std::string, core::Footprint>& library);

}  // namespace ctrlboard::io

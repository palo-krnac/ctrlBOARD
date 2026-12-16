#pragma once

#include <map>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/io/KicadImport.h"

namespace ctrlboard::io {

// Reads an Altium Designer project: a .PrjPcb with the schematic sheets (.SchDoc) and the board (.PcbDoc)
// it names, or one .SchDoc or .PcbDoc alone. These are OLE compound files (as old Office files are).
//
// Board: the outline, the copper layers used, components as footprints with their pads (round,
// rectangular, octagonal; plated and not), nets, tracks, arcs as short pieces, vias (blind and buried
// too), polygons as poured copper, lines of the overlay as silkscreen.
// Schematic: parts with the pins and drawing of their part, designators, comments as values,
// footprints, wires, net labels, power ports as power symbols, ports, junctions, texts. Several sheets
// become sheets inside the first one; their net labels and ports meet by global names.
// What is not taken over is said in report->notes. Throws std::runtime_error when nothing can be read.
core::Board importAltiumProject(const std::string& path, KicadProjectReport* report = nullptr);

// The streams of an OLE compound file by their paths ("Board6/Data"); empty when it is none.
std::map<std::string, std::string> readCompoundFile(const std::string& bytes);
// The board of a .PcbDoc. `parameters`: those of its project (Name, Value), for the special strings of texts
// that name them ('.PCB_Revision').
void importAltiumBoard(const std::string& bytes, core::Board& board, KicadProjectReport* report = nullptr,
                       const std::map<std::string, std::string>& parameters = {});
core::Schematic importAltiumSchematic(const std::string& bytes, KicadProjectReport* report = nullptr);

// Reads an Altium library: the footprints of a .PcbLib or the symbols of a .SchLib (both OLE compound
// files). Footprints: the copper pads (round, rectangular, octagonal; through-hole and surface-mount),
// lines and arcs of the overlay as silkscreen, a courtyard around the pads and the silkscreen, and the
// openings of the mask and the stencil the maker draws as pads or regions of their own (solder-mask-
// defined pads) as drawings on the mask and paste layers, beside the margins the pads have by hand.
// Mechanical layers and 3D bodies are left out.
// Symbols: pins, lines, rectangles, polylines, polygons, circles and arcs, the description and the
// parameters as fields, the footprint the part names; a part of several parts becomes a symbol of
// several units. What is left out is said in report->notes. Throws std::runtime_error when the bytes
// are no Altium library.
struct AltiumLibrary {
    std::vector<core::Footprint> footprints;
    std::vector<core::SymbolDef> symbols;
};
AltiumLibrary importAltiumLibrary(const std::string& bytes, KicadProjectReport* report = nullptr);

}  // namespace ctrlboard::io

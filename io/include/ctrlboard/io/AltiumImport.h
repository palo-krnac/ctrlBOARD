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
void importAltiumBoard(const std::string& bytes, core::Board& board, KicadProjectReport* report = nullptr);
core::Schematic importAltiumSchematic(const std::string& bytes, KicadProjectReport* report = nullptr);

}  // namespace ctrlboard::io

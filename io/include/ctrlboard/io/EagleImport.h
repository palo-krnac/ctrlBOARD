#pragma once

#include <string>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/io/KicadImport.h"

namespace ctrlboard::io {

// Reads an EAGLE project (EAGLE 6 and later, and Fusion Electronics: XML files). `path` is the .sch or
// the .brd; the other file of the same name next to it is read too when it is there.
//
// Schematic: parts with their symbols as the libraries inside the file draw them (gates of a device
// become units), values, packages, nets as wires with their names, labels, junctions, supply symbols as
// power symbols, texts and lines on the sheets. A file of several sheets gets one box per further sheet
// on the first; nets that run over sheets are named globally there.
// Board: the outline (layer Dimension, with holes as cut-outs), the copper layers used, elements as
// footprints with their pads and drawings (tPlace, bPlace, tDocu), signals with tracks (arcs as short
// pieces), vias (blind and buried too) and polygons as poured copper.
// What is not taken over is said in report->notes. Throws std::runtime_error when nothing can be read.
core::Board importEagleProject(const std::string& path, KicadProjectReport* report = nullptr);

// The XML of an EAGLE board or schematic, read on its own (for tests and the MCP).
void importEagleBoard(const std::string& text, core::Board& board, KicadProjectReport* report = nullptr);
core::Schematic importEagleSchematic(const std::string& text, KicadProjectReport* report = nullptr);

}  // namespace ctrlboard::io

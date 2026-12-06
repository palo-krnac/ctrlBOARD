#pragma once

#include <string>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::io {

struct SvgOptions {
    bool airwires = true;    // draw the missing connections
    bool references = true;  // draw the reference of every footprint
    double pixelsPerMm = 20;
};

// A picture of the board as SVG text: copper by layer, vias, outline.
std::string renderSvg(const core::Board& board, const SvgOptions& options = {});

// A picture of the schematic as SVG: symbols with their references, values
// and pin names, wires, junctions and labels.
std::string renderSchematicSvg(const core::Schematic& schematic);

// Bill of materials as CSV: one row per group of equal parts (same value,
// footprint and part number). Parts marked "do not place" come last, in
// their own rows, with DNP set.
std::string bomCsv(const core::Board& board);

// Placement file for a pick-and-place machine as CSV: one row per part to
// place, with the centre in millimetres, rotation in degrees and side.
// Parts marked "do not place" and parts without surface-mount pads are left out.
std::string placementCsv(const core::Board& board);

// Placement file in the KiCad .pos text format, which OpenPnP reads
// (File > Import Board > KiCAD .pos). OpenPnP takes the two sides as two
// files, so this writes one side. As in KiCad's own files for OpenPnP, parts
// on the back have their X negated and their rotation as seen from the front.
// Values and footprint names are written without spaces.
std::string placementPos(const core::Board& board, core::Side side);

}  // namespace ctrlboard::io

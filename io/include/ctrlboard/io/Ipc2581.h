#pragma once

#include <string>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::io {

// The board as one IPC-2581 revision C file (XML): what a board house and an assembler need in one place,
// in place of Gerber, drill, pick-and-place and BOM files.
//   - the layers: copper, solder mask, paste, silkscreen, a drill layer for each span of holes, with the
//     stack of the board (copper and dielectric thicknesses);
//   - the outline of the board with its cutouts;
//   - each footprint as a package (pins and their shapes) and each part as a component on its side;
//   - the nets with the pins they join;
//   - the copper of every layer by net: pads, tracks, vias, poured copper; the mask and paste openings,
//     the silkscreen, the holes and slots (plated, not plated, vias);
//   - the bill of materials.
// Millimetres, everything seen from the front. The file keeps to the schema of IPC-2581C.
std::string ipc2581(const core::Board& board, const std::string& name);

}  // namespace ctrlboard::io

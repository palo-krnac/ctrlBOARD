#pragma once

#include <map>
#include <string>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::io {

// The board as an ODB++ (version 8.1) job: the directory tree board houses and assemblers read in place of
// Gerber, drill and placement files. Files by path inside the job, the job's folder first ("name/matrix/matrix").
//   - matrix: the layers from the front to the back - component layer, paste, silkscreen, mask, the
//     copper layers, then the same for the back - and a drill layer for each span of holes;
//   - steps/pcb/profile: the outline of the board with its cutouts;
//   - steps/pcb/layers/*/features: pads, tracks, vias and poured copper of each copper layer; mask and
//     paste openings; silkscreen as strokes; drilled holes and slots (plated, not plated, vias);
//   - steps/pcb/layers/comp_+_top|bot/components: the parts with their pins (toeprints);
//   - steps/pcb/eda/data: the nets with what each joins (pins, tracks, vias, feature by feature) and each
//     footprint as a package with its pins.
// Millimetres; symbols in micrometres, as ODB++ asks.
std::map<std::string, std::string> odbFiles(const core::Board& board, const std::string& name);

// The same as one ZIP archive, as board houses take it.
std::string odbArchive(const core::Board& board, const std::string& name);

}  // namespace ctrlboard::io

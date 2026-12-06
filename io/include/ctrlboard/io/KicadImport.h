#pragma once

#include <string>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::io {

// Reads one KiCad footprint (the text of a .kicad_mod file) into a ctrlBOARD
// library footprint. This is a one-way import: ctrlBOARD keeps its libraries
// in its own format. Pads come over with their type, shape, size, drill and
// layer side; drawings (silkscreen, courtyard) are not imported yet.
// Throws std::runtime_error when the text is not a footprint.
core::Footprint importKicadFootprint(const std::string& text);

}  // namespace ctrlboard::io

#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

// Reading the outline of a board from a drawing of a mechanical CAD program.
namespace ctrlboard::io {

struct DxfOutline {
    std::vector<std::vector<core::Point>> loops;  // closed shapes, the largest first
    std::vector<std::string> layers;              // the layers the drawing has shapes on
    int open = 0;                                 // pieces that close no shape and are left out
    int skipped = 0;                              // entities of kinds that are not read (splines, texts, blocks...)
};

// The closed shapes of a DXF text: lines, polylines (with their bulges), arcs and circles, joined end
// to end. Lengths follow $INSUNITS (inches, millimetres, centimetres, metres; none = millimetres).
// An empty layer takes every layer. Throws std::runtime_error when the text is no DXF.
DxfOutline readDxfOutline(const std::string& text, const std::string& layer = {});

// The largest shape becomes the outline of the board, the shapes inside it its cut-outs.
// Returns the number of cut-outs; throws std::runtime_error when the drawing has no closed shape.
int applyDxfOutline(core::Board& board, const DxfOutline& drawing);

}  // namespace ctrlboard::io

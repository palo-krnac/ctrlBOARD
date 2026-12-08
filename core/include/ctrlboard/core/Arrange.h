#pragma once

#include <vector>

#include "ctrlboard/core/Board.h"

// Putting placed footprints in order: lining them up, spreading them evenly
// and repeating one of them in rows and columns. A locked footprint stays
// where it is in all of them.
namespace ctrlboard::core {

enum class Align { Left, Right, Top, Bottom, CentreX, CentreY };

// The pads of a footprint in board coordinates: the smallest upright box around them.
struct PadBox {
    Coord left = 0, right = 0, bottom = 0, top = 0;
};
PadBox padBounds(const Footprint& footprint);

// Lines the footprints up by the edge of their pads, or by their middles.
// The edge is that of the outermost footprint. Returns how many moved.
int alignFootprints(Board& board, const std::vector<int>& indices, Align align);

// Spreads the footprints so that their middles are evenly apart between the
// two outermost ones, along X or along Y. Returns how many moved.
int distributeFootprints(Board& board, const std::vector<int>& indices, bool horizontal);

// Copies of one footprint in columns and rows, the first place being the
// footprint itself. The copies get the next free references and their pads
// belong to no net. Returns the indices of the new footprints.
std::vector<int> arrayFootprint(Board& board, int index, int columns, int rows, Coord dx, Coord dy);

} // namespace ctrlboard::core

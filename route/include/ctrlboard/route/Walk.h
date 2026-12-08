#pragma once

#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::route {

// For drawing tracks by hand: the program looks where a track may go.

// True when a track of this net on this layer from `a` to `b` keeps the rules of the board
// against everything that is not of its net: pads, tracks, vias, holes, the edge of the
// board and the areas kept free of copper. Poured copper does not count: it is poured
// again around what is drawn.
bool trackIsClear(const core::Board& board, int net, int layer, core::Point a, core::Point b);

// A way for a track of this net on this layer from `from` to `to` that goes around what is
// in its way: the corners of a line of level, upright and 45 degree pieces, `from` first.
// A track along it passes trackIsClear. Empty when there is no way within reach, or when
// `from` or `to` itself has no room for the track.
std::vector<core::Point> walkAround(const core::Board& board, int net, int layer, core::Point from, core::Point to);

}  // namespace ctrlboard::route

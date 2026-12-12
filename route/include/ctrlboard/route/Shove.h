#pragma once

#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::route {

// Pushing other tracks aside, as KiCad's interactive router does: a new track of `net` from `a` to `b` on
// `layer` that runs into tracks of other nets moves them out of its way. Each track it touches is bent
// around it at the distance the rules ask for, along the eight directions, and joins its old way again
// beyond it. Only tracks are moved, not pads or vias; a track that would have to cross the new one, that
// ends on a pad or via where it is touched, that is locked, or whose new way runs into something else,
// stops it.
struct Shove {
    bool ok = false;
    std::vector<core::Track> tracks;   // all tracks of the board after the push (the new track not among them)
    int moved = 0;                     // how many tracks of other nets were bent
};
// `width` 0: the width of the net on that layer.
Shove shoveTracks(const core::Board& board, int net, int layer, core::Point a, core::Point b, core::Coord width = 0);

}  // namespace ctrlboard::route

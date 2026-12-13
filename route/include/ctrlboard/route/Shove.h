#pragma once

#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::route {

// Pushing other tracks aside, as KiCad's interactive router does: a new track of `net` from `a` to `b` on
// `layer` that runs into tracks of other nets moves them out of its way. Each track it touches is bent
// around it at the distance the rules ask for, along the eight directions, and joins its old way again
// beyond it. A via of another net in the way steps aside, straight away from the new track, and the
// tracks that end on it follow it. Pads are never moved; a track that would have to cross the new one,
// that ends on a pad or via where it is touched, a locked track or via, a via in a pad, or anything whose
// new place runs into something else, stops it.
struct Shove {
    bool ok = false;
    std::vector<core::Track> tracks;   // all tracks of the board after the push (the new track not among them)
    int moved = 0;                     // how many tracks of other nets were bent and vias moved
    std::vector<core::Via> vias;       // all vias of the board after the push
    int viasMoved = 0;
};
// Dragging a track that is laid already, as KiCad's drag does: the piece moves across itself by `by` (only
// the part of it across the piece counts), the pieces it meets slide along their own lines so they keep
// their directions, and where it ends on a pad, a via or a branch a 45 degree piece joins it to the old
// end. With `shove` the tracks and vias of other nets in the way are pushed aside; without it the drag
// is refused when the new place breaks the rules. A locked track does not move.
struct Drag {
    bool ok = false;
    std::vector<core::Track> tracks;   // all tracks of the board after the drag; the dragged one is the last
    std::vector<core::Via> vias;       // all vias after it
    int moved = 0;                     // tracks and vias of other nets pushed aside
};
Drag dragTrack(const core::Board& board, int track, core::Point by, bool shove = true);

// `width` 0: the width of the net on that layer.
Shove shoveTracks(const core::Board& board, int net, int layer, core::Point a, core::Point b, core::Coord width = 0);

}  // namespace ctrlboard::route

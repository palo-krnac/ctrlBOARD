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
// Dragging a corner of a laid track to `to`, as KiCad's corner drag does: the two tracks that meet there
// follow it from their far ends, each laid along the eight directions (straight, or straight and 45
// degrees, keeping its old direction where it leaves the far end). Only a corner of exactly two tracks of
// one net, width and layer, with no via or pad on it; locked tracks do not move. With `shove` what is in
// the way is pushed aside; without it the drag is refused when the rules break. The moved pieces come last.
Drag dragCorner(const core::Board& board, int track, bool atB, core::Point to, bool shove = true);

// `width` 0: the width of the net on that layer.
// After a push, corners the pushes left for nothing (a track that comes back up between two pushes and
// goes down again) are taken out where a shorter way keeps the rules.
Shove shoveTracks(const core::Board& board, int net, int layer, core::Point a, core::Point b, core::Coord width = 0);
// Several new tracks at once, of one or more nets (the two tracks of a differential pair): each in turn
// pushes what is in its way. The new tracks, and every track and via of their nets, are never pushed.
// `tracks` in the result holds the board's tracks without the new ones.
Shove shoveMany(const core::Board& board, const std::vector<core::Track>& laid);

}  // namespace ctrlboard::route

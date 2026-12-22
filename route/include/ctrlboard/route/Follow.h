#pragma once

#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/route/Hand.h"

namespace ctrlboard::route {

// A track laid along something: beside the track of another net or the edge of the board, at the distance the
// rules ask for, round its corners and arcs (Allegro's contour hug); or along a line drawn freely by hand
// (Allegro's scribble).

struct FollowWay {
    bool found = false;                 // there is something to follow near the cursor
    bool clear = false;                 // the way beside it keeps the rules
    std::vector<core::Point> points;    // the last corner first
    std::vector<core::Coord> bows;      // of each piece: 0 straight, else an arc as in Track::bow
    std::vector<core::Point> line() const;   // the way as a row of points, the arcs in short pieces
};

// From `from` on to the line beside the track (or the board's edge) nearest to `cursor`, no further than `reach`
// (nm) from it, and along it to beside the cursor. `width` of the new track, 0: the width of the net; `before`:
// the direction of the piece laid last.
FollowWay followWay(const core::Board& board, int net, int layer, core::Point from, core::Point cursor, core::Coord width, core::Vec2 before, double reach);

// Along a line drawn by hand: as few pieces along the eight directions as keep within `tolerance` (nm) of it, around
// what is in the way. `to`: where it ends, a pad perhaps (options.landing). When part of the way cannot be laid the
// result is not clear and holds what can.
HandWay scribbleWay(const core::Board& board, int net, int layer, core::Point from, const std::vector<core::Point>& drawn, core::Point to, double tolerance,
                    const HandOptions& options = {});

}  // namespace ctrlboard::route

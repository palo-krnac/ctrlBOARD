#pragma once

#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Copper.h"

namespace ctrlboard::route {

// For drawing tracks by hand: the program looks where a track may go.

// True when a track of this net on this layer from `a` to `b` keeps the rules of the board
// against everything that is not of its net: pads, tracks, vias, holes, the edge of the
// board and the areas kept free of copper. Poured copper does not count: it is poured
// again around what is drawn.
bool trackIsClear(const core::Board& board, int net, int layer, core::Point a, core::Point b);
// The same for a track of a width of its own.
bool trackIsClear(const core::Board& board, int net, int layer, core::Point a, core::Point b, core::Coord width);

// trackIsClear for many tracks against one board that does not change in between: its copper is
// gathered once. The board must outlive the check and stay as it was.
class ClearanceCheck {
public:
    explicit ClearanceCheck(const core::Board& board);
    bool track(int net, int layer, core::Point a, core::Point b, core::Coord width) const;

private:
    const core::Board& m_board;
    std::vector<core::CopperItem> m_copper;
    std::vector<core::Shape> m_holes;
};

// A straight track from `a` to `b` that has no room at its full width where it leaves a pad at `a`
// (or reaches one at `b`) between close neighbours: it may run there at the narrowest width of the
// rules and widen at `split`. Found only when the rest of the track is clear at its full width,
// the narrow piece is clear, no longer than `reach`, and the rules have a narrowest width under
// the width of the net.
struct Neck {
    bool found = false;
    bool atStart = true;   // the narrow piece is the one at `a`; else the one at `b`
    core::Point split;
    core::Coord width = 0; // of the narrow piece
};
Neck neckDown(const core::Board& board, int net, int layer, core::Point a, core::Point b, bool padAtA, bool padAtB, core::Coord reach = 0);

// A way for a track of this net on this layer from `from` to `to` that goes around what is
// in its way: the corners of a line of level, upright and 45 degree pieces, `from` first.
// A track along it passes trackIsClear. Empty when there is no way within reach, or when
// `from` or `to` itself has no room for the track.
std::vector<core::Point> walkAround(const core::Board& board, int net, int layer, core::Point from, core::Point to);
// The same for a track of a width of its own. `nearest`: when `to` has no room or cannot be come to, the way goes to
// the place nearest to it that can.
std::vector<core::Point> walkAround(const core::Board& board, int net, int layer, core::Point from, core::Point to, core::Coord width, bool nearest = false);

// For a differential pair drawn by hand: the line between its two tracks, taken as one track `fat`
// wide (both tracks and the gap) to which the copper of both nets is its own.
bool pairIsClear(const core::Board& board, int positive, int negative, int layer, core::Point a, core::Point b, core::Coord fat);
std::vector<core::Point> walkAroundPair(const core::Board& board, int positive, int negative, int layer, core::Point from, core::Point to, core::Coord fat);

}  // namespace ctrlboard::route

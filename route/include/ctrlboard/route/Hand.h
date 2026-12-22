#pragma once

#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Copper.h"

namespace ctrlboard::route {

// The track under the mouse while it is drawn by hand, as KiCad's interactive router lays it: always along the
// eight directions, from the last corner exactly to where it is to end, in two pieces - a straight one and one
// at 45 degrees - or three where that leaves or reaches a pad along the pad. Which comes first follows the hand
// (the posture); where that way is taken, the other one, then the corner moved along, then the tracks in the way
// pushed aside, then a way around.

enum class Posture { Any, Straight, Diagonal };   // the piece that leaves the last corner

struct HandOptions {
    Posture posture = Posture::Any;
    bool fixed = false;          // asked for with a key: kept wherever it keeps the rules
    core::Vec2 before{0, 0};     // the direction of the piece laid last; no sharp corner is made with it
    // The long axis of the pad a track leaves or reaches, (0, 0) for one that has none (round, square, no pad),
    // and half its length.
    core::Vec2 startAxis{0, 0}, endAxis{0, 0};
    double startHalf = 0, endHalf = 0;
    bool padAtStart = false, padAtEnd = false;   // where the track may be narrowed between close neighbours
    bool landing = false;        // the end is a pad, a via or a track of the net: nothing else will do
    bool shove = false, walk = false;
    core::Coord width = 0;       // of the track; 0: the width of the net on the layer
};

struct HandWay {
    std::vector<core::Point> points;      // the last corner first
    std::vector<core::Coord> widths;      // of each piece; 0: the width of the net there
    bool clear = false;                   // keeps the rules of the board
    bool pushed = false;                  // with the tracks and vias of the board as below
    std::vector<core::Track> tracks;
    std::vector<core::Via> vias;
};

// Without `landing`, an end where the track has no room is moved to the nearest place where it has.
HandWay handWay(const core::Board& board, int net, int layer, core::Point from, core::Point to, const HandOptions& options = {});

// The shapes handWay would try first, the best one first, without looking at the board: for a pair, whose two
// tracks are checked by themselves.
std::vector<std::vector<core::Point>> handShapes(core::Point from, core::Point to, const HandOptions& options = {});

// A way with corners it does not need made simpler: two corners joined by a straight piece and one at 45
// degrees wherever that is free and no longer. Every piece of the result lies along the eight directions.
std::vector<core::Point> tidyWay(const core::Board& board, int net, int layer, const std::vector<core::Point>& way, core::Coord width = 0);

// True for level, upright and 45 degree pieces.
bool alongEight(core::Point a, core::Point b);

}  // namespace ctrlboard::route

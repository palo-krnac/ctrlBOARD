#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::core {

// How long the copper of a net is: the sum of its tracks, in nanometres. Vias and poured
// copper do not count; teardrops neither.
double netLength(const Board& board, int net);

// The nets a length group names, by their indices, in the order of the board's nets.
std::vector<int> lengthGroupNets(const Board& board, const Board::LengthGroup& group);

// How a length group stands: the length its nets are held to (its target, or its longest routed
// net) and each routed net with its length. Nets with no track yet are left out.
struct LengthGroupState {
    double reference = 0;  // nm; 0 when nothing of it is routed
    struct Net {
        int net = 0;
        double length = 0;
        bool fits = true;  // within the tolerance of the reference
    };
    std::vector<Net> nets;
    int off = 0;  // how many do not fit
};
LengthGroupState lengthGroupState(const Board& board, const Board::LengthGroup& group);

// Two nets that carry one signal as a pair: USB_DP / USB_DM, CLK_P / CLK_N, RX+ / RX-.
struct DiffPair {
    std::string name;  // what the two names share: "USB_D", "CLK", "RX"
    int positive = 0;  // net indices
    int negative = 0;
};

// The pairs among the nets of the board, by their names: the same name ending in
// P and N, + and -, or DP and DM (with or without an underscore before it).
std::vector<DiffPair> findDiffPairs(const Board& board);

// How the two nets of a pair run together: where a track of one lies beside a track of the other
// (parallel, on the same layer, no further apart than three times `gap`). A track that leaves a pad
// of the pair is not counted: there the two come out of their pads as far apart as the part has them.
struct DiffPairCoupling {
    double coupled = 0;   // nm of the positive net that have the negative beside them
    double off = 0;       // nm of that where the gap is not `gap`, by more than a tenth of it (10 um at least)
    double worst = 0;     // the gap furthest from `gap` that was found, nm; 0 when none is off
    Point at;             // where the worst one is
};
DiffPairCoupling diffPairCoupling(const Board& board, const DiffPair& pair, Coord gap);

// How much of a differential pair does not run side by side: for each of its nets, the length of its
// tracks with no track of the other net beside them (parallel, on the same layer, at most `reach`
// apart copper to copper), pieces out of pads included; the larger of the two, and the middle of the
// longest such stretch.
struct DiffPairUncoupled {
    double length = 0;  // nm
    Point at;
};
DiffPairUncoupled diffPairUncoupled(const Board& board, const DiffPair& pair, Coord reach);

// The two tracks of a pair from the line between them: each goes `distance` to a side of `centre`,
// `left` on the left seen along it, and turns where the centre line turns, so the two stay side by
// side round every corner. Points of the centre line that repeat or lie on a straight run are left
// out. Throws std::invalid_argument when the line has fewer than two different points, turns back
// on itself, or has a piece too short for the inner track to get round its corners.
struct PairPaths {
    std::vector<Point> left, right;
};
PairPaths offsetPair(const std::vector<Point>& centre, Coord distance);
// Lays both tracks of a pair along a centre line on a layer: `gap` between their edges, each
// `width` wide, the positive one on the left seen along the line (or on the right). Returns how
// many tracks were added. Throws as offsetPair, and for a gap or width that is not positive.
int routePairAlong(Board& board, const DiffPair& pair, const std::vector<Point>& centre, int layer, Coord gap, Coord width, bool positiveLeft = true);

}  // namespace ctrlboard::core

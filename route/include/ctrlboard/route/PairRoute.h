#pragma once

#include <string>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Length.h"

namespace ctrlboard::route {

struct PairRouteOptions {
    core::Coord gap = 0;      // between the edges of the two tracks; 0 = what the class of the pair asks for (pairGapOn)
    core::Coord width = 0;    // of each track; 0 = the width of the positive net
    bool vias = true;         // may change the layer with a pair of vias side by side
    bool match = true;        // make the shorter track as long as the other with small bumps
    core::Coord tolerance = core::fromMm(0.025);   // a skew up to this is left as it is
};

struct PairRouteResult {
    bool done = false;
    std::string reason;       // why not, for the user or the agent
    std::string note;         // what else to know, when it was routed
    int tracks = 0, vias = 0;
    double positiveMm = 0, negativeMm = 0;   // of each whole net afterwards
    double skewMm = 0;        // how much longer one of them is
    int bumps = 0;            // of the meander that evened them out
};

// Routes a differential pair from its pads at one end to its pads at the other: the two tracks run side
// by side at the gap the rules ask for, around everything in their way, and change the layer together
// through two vias side by side when that is shorter or the only way. The positive and the negative pad of
// each end lie close together; with more pads than two a net is joined between the two furthest apart. Both nets get the same length when `match`
// is set. Everything laid keeps the rules of the board; when that is not possible nothing is laid.
PairRouteResult routeDiffPair(core::Board& board, const core::DiffPair& pair, const PairRouteOptions& options = {});

}  // namespace ctrlboard::route
